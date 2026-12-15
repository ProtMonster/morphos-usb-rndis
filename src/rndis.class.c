/*
 * Licence: AROS Public License 1.1 (see LICENSE.APL)
 *
 * The contents of this file are subject to the AROS Public License Version
 * 1.1 (the "License"); you may not use this file except in compliance with
 * the License. You may obtain a copy of the License at
 * http://www.aros.org/license.html
 *
 * Software distributed under the License is distributed on an "AS IS" basis,
 * WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License
 * for the specific language governing rights and limitations under the
 * License.
 *
 * The Original Code is the AROS rndis.class (AROS source tree,
 * rom/usb/classes/rndis). The Initial Developer of the Original Code is
 * the AROS Development Team.
 *
 * Contributor(s): ProtMonster (Bertold Mayer), December 2026: MorphOS port.
 * This file is derived from the AROS original. The changes and their dates
 * are described in CHANGES.md and in the comments below.
 */

/*
 * rndis.class.c - Poseidon binding, worker task and packet I/O.
 *
 * Ported from the AROS rndis.class (rom/usb/classes/rndis). Main changes:
 *   - library entry points moved to lib.c (MorphOS calling convention),
 *   - the worker task is started with exec's NewCreateTask() as native
 *     PowerPC code and gets its unit pointer as a normal C argument,
 *   - SANA-II copy callbacks are called through the 68k emulation interface
 *     (they are 68k-ABI functions on MorphOS),
 *   - the RNDIS control interface number is taken from the USB descriptors
 *     instead of being hard-wired to 0,
 *   - outgoing transfers that are an exact multiple of the USB packet size
 *     are padded by one byte (same trick as Linux usbnet),
 *   - a failed RNDIS handshake now makes the binding fail cleanly and is
 *     reported in the Poseidon log.
 *
 * Data flow overview:
 *
 *   network stack --CMD_WRITE--> dev.c queue --> worker task --> nWritePacket()
 *        --> RNDIS header + Ethernet frame --> USB bulk OUT --> phone
 *
 *   phone --> USB bulk IN --> worker task --> urndis_rx() (strip RNDIS header)
 *        --> nReadPacket() --> matching CMD_READ request of the stack
 */

#include "rndis.class.h"

static void nEthTask(struct NepClassEth *ncp);
static struct NepClassEth * nAllocEth(struct NepClassEth *ncp);
static void nFreeEth(struct NepClassEth *ncp);

/* ---------------------------------------------------------------------- */
/* Poseidon class interface                                                */
/* ---------------------------------------------------------------------- */

/*
 * nAttemptInterfaceBinding - Poseidon asks: "do you want this interface?"
 * We accept the two known RNDIS control interface signatures:
 *   - class 0xE0 (Wireless) / subclass 1 / protocol 3   <- Samsung Galaxy A56
 *   - class 0x02 (CDC)      / subclass 2 / protocol 0xFF (older Android, Linux g_ether)
 * The data travels over a separate CDC-Data interface (class 10), which the
 * worker task looks up by itself.
 */
struct NepClassEth * nAttemptInterfaceBinding(struct NepEthBase *nh, struct PsdInterface *pif)
{
    struct Library *ps;
    IPTR ifclass = 0;
    IPTR subclass = 0;
    IPTR proto = 0;

    KPRINTF(1, ("nAttemptInterfaceBinding(%08lx)\n", pif));

    if((ps = OpenLibrary("poseidon.library", 4)))
    {
        psdGetAttrs(PGA_INTERFACE, pif,
                    IFA_Class, &ifclass,
                    IFA_SubClass, &subclass,
                    IFA_Protocol, &proto,
                    TAG_DONE);
        CloseLibrary(ps);

        if(((ifclass == 2)   && (subclass == 2) && (proto == 255)) ||
           ((ifclass == 224) && (subclass == 1) && (proto == 3)))
        {
            return(nForceInterfaceBinding(nh, pif));
        }
    }
    return(NULL);
}

/*
 * nAllocUnit - create a new, empty unit and add it to the class's unit list.
 * Must be called in Forbid() state. devidstr is Poseidon's unique ID of the
 * phone ("" for a placeholder created by OpenDevice()), unitno is the unit
 * number or -1 to pick one later. Units are freed only by the class expunge.
 */
struct NepClassEth * nAllocUnit(struct NepEthBase *nh, CONST_STRPTR devidstr, ULONG unitno)
{
    struct NepClassEth *ncp;

    if(!(ncp = AllocVec(sizeof(struct NepClassEth), MEMF_PUBLIC|MEMF_CLEAR)))
    {
        return(NULL);
    }
    if(!(ncp->ncp_CDC = AllocVec(sizeof(struct ClsDevCfg), MEMF_PUBLIC|MEMF_CLEAR)))
    {
        FreeVec(ncp);
        return(NULL);
    }
    /* IORequests may be queued even while no worker task exists. */
    ncp->ncp_ClsBase = nh;
    ncp->ncp_UnitNo = unitno;
    ncp->ncp_UsingDefaultCfg = TRUE;
    NewList(&ncp->ncp_Unit.unit_MsgPort.mp_MsgList);
    ncp->ncp_Unit.unit_MsgPort.mp_Flags = PA_IGNORE;
    NewList(&ncp->ncp_OrphanQueue);
    NewList(&ncp->ncp_WriteQueue);
    NewList(&ncp->ncp_BufManList);
    NewList(&ncp->ncp_EventList);
    NewList(&ncp->ncp_TrackList);
    NewList(&ncp->ncp_Multicasts);
    strncpy((char *) ncp->ncp_DevIDString, (char *) devidstr, 127);
    AddTail(&nh->nh_Units, &ncp->ncp_Unit.unit_MsgPort.mp_Node);
    return(ncp);
}

/*
 * nForceInterfaceBinding - set up a unit for the phone and start the worker
 * task. Blocks until the task has finished the RNDIS handshake (or failed).
 */
struct NepClassEth * nForceInterfaceBinding(struct NepEthBase *nh, struct PsdInterface *pif)
{
    struct Library *ps;
    struct PsdConfig *pc = NULL;
    struct PsdDevice *pd = NULL;
    struct NepClassEth *ncp;
    struct NepClassEth *tmpncp;
    STRPTR devname = NULL;
    STRPTR devidstr = NULL;
    IPTR prodid = 0;
    IPTR vendid = 0;
    IPTR ifnum = 0;
    ULONG unitno;
    BOOL  unitfound;
    struct Task *task;

    KPRINTF(1, ("nForceInterfaceBinding(%08lx)\n", pif));

    if(!(ps = OpenLibrary("poseidon.library", 4)))
    {
        return(NULL);
    }

    /* Resolve the parent device from the (control) interface we were handed. */
    psdGetAttrs(PGA_INTERFACE, pif,
                IFA_Config, &pc,
                IFA_InterfaceNum, &ifnum,
                TAG_END);
    if(pc)
    {
        psdGetAttrs(PGA_CONFIG, pc, CA_Device, &pd, TAG_END);
    }
    if(!pd)
    {
        CloseLibrary(ps);
        return(NULL);
    }
    psdGetAttrs(PGA_DEVICE, pd,
                DA_ProductID, &prodid,
                DA_VendorID, &vendid,
                DA_ProductName, &devname,
                DA_IDString, &devidstr,
                TAG_END);
    if(!devidstr)
    {
        devidstr = (STRPTR) "";
    }

    Forbid();

    /* A phone that was connected before gets its old unit back. */
    unitfound = FALSE;
    unitno = (ULONG) -1;
    ncp = (struct NepClassEth *) nh->nh_Units.lh_Head;
    while(ncp->ncp_Unit.unit_MsgPort.mp_Node.ln_Succ)
    {
        if(!strcmp((char *) ncp->ncp_DevIDString, (char *) devidstr))
        {
            if(ncp->ncp_Task)
            {
                /* Already bound and running: refuse a second binding. */
                Permit();
                CloseLibrary(ps);
                return(NULL);
            }
            unitno = ncp->ncp_UnitNo;
            unitfound = TRUE;
            break;
        }
        ncp = (struct NepClassEth *) ncp->ncp_Unit.unit_MsgPort.mp_Node.ln_Succ;
    }
    if(!unitfound)
    {
        /* A unit opened by the network stack before any phone was plugged
         * in (placeholder, empty ID) is adopted by the first phone. */
        ncp = (struct NepClassEth *) nh->nh_Units.lh_Head;
        while(ncp->ncp_Unit.unit_MsgPort.mp_Node.ln_Succ)
        {
            if((ncp->ncp_DevIDString[0] == 0) && !ncp->ncp_Task)
            {
                strncpy((char *) ncp->ncp_DevIDString, (char *) devidstr, 127);
                unitno = ncp->ncp_UnitNo;
                unitfound = TRUE;
                break;
            }
            ncp = (struct NepClassEth *) ncp->ncp_Unit.unit_MsgPort.mp_Node.ln_Succ;
        }
    }
    if(!unitfound)
    {
        if(!(ncp = nAllocUnit(nh, devidstr, (ULONG) -1)))
        {
            Permit();
            CloseLibrary(ps);
            return(NULL);
        }
    }
    ncp->ncp_ClsBase = nh;
    ncp->ncp_Device = pd;
    ncp->ncp_CtrlInterface = pif;
    ncp->ncp_CtrlIfNum = ifnum;
    ncp->ncp_UnitProdID = prodid;
    ncp->ncp_UnitVendorID = vendid;

    /* Find the next free unit number (starting at the configured default). */
    if(unitno == (ULONG) -1)
    {
        unitno = ncp->ncp_CDC->cdc_DefaultUnit;
        tmpncp = (struct NepClassEth *) nh->nh_Units.lh_Head;
        while(tmpncp->ncp_Unit.unit_MsgPort.mp_Node.ln_Succ)
        {
            if(tmpncp->ncp_UnitNo == unitno)
            {
                unitno++;
                tmpncp = (struct NepClassEth *) nh->nh_Units.lh_Head;
            } else {
                tmpncp = (struct NepClassEth *) tmpncp->ncp_Unit.unit_MsgPort.mp_Node.ln_Succ;
            }
        }
    }
    ncp->ncp_UnitNo = unitno;
    Permit();

    /*
     * Start the worker task. We use exec's NewCreateTask() so that the
     * entry point is explicitly native PowerPC code and the unit pointer is
     * passed as a normal C argument. The task signals us (SIGB_SINGLE)
     * once it is up and the RNDIS handshake is done - or when it gave up.
     */
    psdSafeRawDoFmt((STRPTR) ncp->ncp_TaskName, sizeof(ncp->ncp_TaskName),
                    (STRPTR) "rndis.class<%08lx>", ncp);
    ncp->ncp_ReadySignal = SIGB_SINGLE;
    ncp->ncp_ReadySigTask = FindTask(NULL);
    SetSignal(0, SIGF_SINGLE);

    task = NewCreateTask(TASKTAG_PC,        (ULONG) nEthTask,
                         TASKTAG_CODETYPE,  CODETYPE_PPC,
                         TASKTAG_NAME,      (ULONG) ncp->ncp_TaskName,
                         TASKTAG_PRI,       5,
                         TASKTAG_STACKSIZE, 32768,
                         TASKTAG_PPC_ARG1,  (ULONG) ncp,
                         TAG_DONE);
    if(task)
    {
        Wait(1L<<ncp->ncp_ReadySignal);
        if(ncp->ncp_Task)
        {
            ncp->ncp_ReadySigTask = NULL;
            psdAddErrorMsg(RETURN_OK, (STRPTR) libname,
                           (STRPTR) "'%s' linked to %s unit %ld, MAC %02lx:%02lx:%02lx:%02lx:%02lx:%02lx.",
                           devname, (STRPTR) DEVNAME, ncp->ncp_UnitNo,
                           (ULONG) ncp->ncp_MacAddress[0], (ULONG) ncp->ncp_MacAddress[1],
                           (ULONG) ncp->ncp_MacAddress[2], (ULONG) ncp->ncp_MacAddress[3],
                           (ULONG) ncp->ncp_MacAddress[4], (ULONG) ncp->ncp_MacAddress[5]);
            CloseLibrary(ps);
            return(ncp);
        }
    } else {
        psdAddErrorMsg(RETURN_FAIL, (STRPTR) libname, (STRPTR) "Could not start worker task!");
    }
    ncp->ncp_ReadySigTask = NULL;
    CloseLibrary(ps);
    return(NULL);
}

/*
 * nReleaseInterfaceBinding - phone unplugged or binding removed: stop the
 * worker task and wait until it is gone. The unit structure stays, so the
 * network stack's open device handle remains valid (it just goes offline).
 */
void nReleaseInterfaceBinding(struct NepEthBase *nh, struct NepClassEth *ncp)
{
    struct Library *ps;
    STRPTR devname = NULL;

    KPRINTF(1, ("nReleaseInterfaceBinding(%08lx)\n", ncp));

    if((ps = OpenLibrary("poseidon.library", 4)))
    {
        Forbid();
        ncp->ncp_ReadySignal = SIGB_SINGLE;
        ncp->ncp_ReadySigTask = FindTask(NULL);
        if(ncp->ncp_Task)
        {
            Signal(ncp->ncp_Task, SIGBREAKF_CTRL_C);
        }
        Permit();
        while(ncp->ncp_Task)
        {
            Wait(1L<<ncp->ncp_ReadySignal);
        }
        psdGetAttrs(PGA_DEVICE, ncp->ncp_Device, DA_ProductName, &devname, TAG_END);
        psdAddErrorMsg(RETURN_OK, (STRPTR) libname,
                       (STRPTR) "'%s' released, %s unit %ld is offline.",
                       devname, (STRPTR) DEVNAME, ncp->ncp_UnitNo);
        CloseLibrary(ps);
    }
}

/* nGetAttrs - Poseidon/Trident query class information. */
LONG nGetAttrs(struct NepEthBase *nh, ULONG type, APTR usbstruct, struct TagItem *tags)
{
    struct TagItem *ti;
    LONG count = 0;

    KPRINTF(1, ("nGetAttrs(%ld, %08lx, %08lx)\n", type, usbstruct, tags));
    switch(type)
    {
        case UGA_CLASS:
            if((ti = FindTagItem(UCCA_Priority, tags)))
            {
                *((SIPTR *) ti->ti_Data) = -100;
                count++;
            }
            if((ti = FindTagItem(UCCA_Description, tags)))
            {
                *((STRPTR *) ti->ti_Data) = (STRPTR) "RNDIS USB tethering (Android) via " DEVNAME;
                count++;
            }
            if((ti = FindTagItem(UCCA_HasClassCfgGUI, tags)))
            {
                *((IPTR *) ti->ti_Data) = FALSE;   /* no preferences GUI yet */
                count++;
            }
            if((ti = FindTagItem(UCCA_HasBindingCfgGUI, tags)))
            {
                *((IPTR *) ti->ti_Data) = FALSE;
                count++;
            }
            if((ti = FindTagItem(UCCA_AfterDOSRestart, tags)))
            {
                *((IPTR *) ti->ti_Data) = FALSE;
                count++;
            }
            if((ti = FindTagItem(UCCA_UsingDefaultCfg, tags)))
            {
                *((IPTR *) ti->ti_Data) = nh->nh_DummyNCP.ncp_UsingDefaultCfg;
                count++;
            }
            break;

        case UGA_BINDING:
            if((ti = FindTagItem(UCBA_UsingDefaultCfg, tags)))
            {
                *((IPTR *) ti->ti_Data) = ((struct NepClassEth *) usbstruct)->ncp_UsingDefaultCfg;
                count++;
            }
            break;
    }
    return(count);
}

/*
 * nDoMethod - generic method dispatcher used by newer Poseidon versions.
 * We bind at INTERFACE level (not device level): an Android phone is a
 * composite device and other functions (e.g. ADB) must stay available.
 */
IPTR nDoMethod(struct NepEthBase *nh, ULONG methodid, IPTR *methoddata)
{
    KPRINTF(10, ("Do Method %ld\n", methodid));
    switch(methodid)
    {
        case UCM_AttemptInterfaceBinding:
            return((IPTR) nAttemptInterfaceBinding(nh, (struct PsdInterface *) methoddata[0]));

        case UCM_ForceInterfaceBinding:
            return((IPTR) nForceInterfaceBinding(nh, (struct PsdInterface *) methoddata[0]));

        case UCM_ReleaseInterfaceBinding:
            nReleaseInterfaceBinding(nh, (struct NepClassEth *) methoddata[0]);
            return(TRUE);

        default:
            break;
    }
    return(0);
}

/* ---------------------------------------------------------------------- */
/* Worker task                                                             */
/* ---------------------------------------------------------------------- */

/* From here on "ps" means the unit's own poseidon.library base. */
#undef  ps
#define ps ncp->ncp_Base

/* Start a bulk IN transfer into the next free receive buffer. */
static void nStartRead(struct NepClassEth *ncp)
{
    ncp->ncp_ReadPending = ncp->ncp_ReadBuffer[ncp->ncp_ReadBufNum];
    psdSendPipe(ncp->ncp_EPInPipe, ncp->ncp_ReadPending, RNDIS_SLOTSZ);
    ncp->ncp_ReadBufNum ^= 1;
}

/*
 * nEthTask - one per connected phone. Started by nForceInterfaceBinding()
 * with the unit pointer as its argument. Loops until it receives CTRL-C
 * (sent by nReleaseInterfaceBinding()).
 */
static void nEthTask(struct NepClassEth *ncp)
{
    struct PsdPipe *pp;
    ULONG sigmask;
    ULONG sigs;
    LONG ioerr;
    UBYTE *pktptr;
    ULONG pktlen;
    UWORD cnt;
    LONG lastioerr = 0;
    ULONG errcount = 0;
    struct IOSana2Req *ioreq;

    if(!nAllocEth(ncp))
    {
        return; /* nAllocEth() already signalled the parent */
    }

    /* RNDIS handshake: INITIALIZE, read MAC address, set packet filter. */
    if(!urndis_attach(ncp))
    {
        psdAddErrorMsg(RETURN_FAIL, (STRPTR) libname,
                       (STRPTR) "RNDIS handshake failed (is USB tethering switched on?).");
        nFreeEth(ncp);
        return;
    }
    ncp->ncp_AttachOK = TRUE;

    /* Tell nForceInterfaceBinding() that we are up. */
    Forbid();
    if(ncp->ncp_ReadySigTask)
    {
        Signal(ncp->ncp_ReadySigTask, 1L<<ncp->ncp_ReadySignal);
    }
    Permit();

    /* Now online, unless the stack explicitly took us offline. */
    if(!(ncp->ncp_StateFlags & DDF_OFFLINE))
    {
        ncp->ncp_StateFlags |= DDF_ONLINE;
        nDoEvent(ncp, S2EVENT_ONLINE);
    }

    /* Main loop */
    sigmask = (1L<<ncp->ncp_Unit.unit_MsgPort.mp_SigBit)|(1L<<ncp->ncp_TaskMsgPort->mp_SigBit)|SIGBREAKF_CTRL_C;
    do
    {
        /* Keep exactly one bulk IN read pending while online. */
        if((ncp->ncp_StateFlags & DDF_ONLINE) && (ncp->ncp_ReadPending == NULL))
        {
            ncp->ncp_RxCarryLen = 0;  /* new chain of reads: nothing to complete */
            nStartRead(ncp);
        }

        /* Handle finished USB transfers */
        while((pp = (struct PsdPipe *) GetMsg(ncp->ncp_TaskMsgPort)))
        {
            KPRINTF(1, ("Pipe back %08lx\n", pp));

            /* A write finished? Reply the SANA-II request. */
            for(cnt = 0; cnt < 2; cnt++)
            {
                if(pp == ncp->ncp_EPOutPipe[cnt])
                {
                    if((ioreq = ncp->ncp_WritePending[cnt]))
                    {
                        ioerr = psdGetPipeError(pp);
                        if(ioerr)
                        {
                            psdAddErrorMsg(RETURN_WARN, (STRPTR) libname,
                                           (STRPTR) "Eth transmit failed: %s (%ld)",
                                           psdNumToStr(NTS_IOERR, ioerr, (STRPTR) "unknown"), ioerr);
                            nDoEvent(ncp, S2EVENT_ERROR|S2EVENT_TX);
                            ioreq->ios2_DataLength   = 0;
                            ioreq->ios2_Req.io_Error = S2ERR_TX_FAILURE;
                            ioreq->ios2_WireError    = S2WERR_GENERIC_ERROR;
                            psdDelayMS(50);
                        }
                        ReplyMsg((struct Message *) ioreq);
                        ncp->ncp_WritePending[cnt] = NULL;
                    }
                    break;
                }
            }

            /* A read finished? Process the data and start the next read. */
            if(pp == ncp->ncp_EPInPipe)
            {
                if((pktptr = ncp->ncp_ReadPending))
                {
                    ioerr = psdGetPipeError(pp);
                    pktlen = psdGetPipeActual(pp);
                    KPRINTF(1, ("ReadBack with %ld bytes.\n", pktlen));

                    /* Interleave the next read as soon as possible. */
                    if(ncp->ncp_StateFlags & DDF_ONLINE)
                    {
                        nStartRead(ncp);
                    } else {
                        ncp->ncp_ReadPending = NULL;
                    }

                    if(ioerr)
                    {
                        if(lastioerr != ioerr)
                        {
                            psdAddErrorMsg(RETURN_WARN, (STRPTR) libname,
                                           (STRPTR) "Eth receive failed: %s (%ld)",
                                           psdNumToStr(NTS_IOERR, ioerr, (STRPTR) "unknown"), ioerr);
                            errcount = 0;
                        } else {
                            errcount++;
                            if(errcount > 20)
                            {
                                psdAddErrorMsg(RETURN_FAIL, (STRPTR) libname,
                                               (STRPTR) "Too many receive errors, giving up.");
                                Signal(ncp->ncp_Task, SIGBREAKF_CTRL_C);
                            }
                        }
                        lastioerr = ioerr;
                        ncp->ncp_RxCarryLen = 0;
                        psdDelayMS(50);
                        break;
                    } else {
                        lastioerr = 0;
                        urndis_rx(ncp, pktptr, pktlen);
                    }
                }
            }
        }

        /* Send queued packets while a write buffer is free. */
        Forbid();
        while((!ncp->ncp_WritePending[ncp->ncp_WriteBufNum]) && ncp->ncp_WriteQueue.lh_Head->ln_Succ)
        {
            ioreq = (struct IOSana2Req *) RemHead(&ncp->ncp_WriteQueue);
            Permit();
            if(!nWritePacket(ncp, ioreq))
            {
                /* Not sent: nWritePacket() set the error fields. */
                ReplyMsg((struct Message *) ioreq);
            }
            Forbid();
        }
        Permit();

        sigs = Wait(sigmask);

    } while(!(sigs & SIGBREAKF_CTRL_C));

    /* Shutting down: abort everything that is still in flight. */
    Forbid();
    for(cnt = 0; cnt < 2; cnt++)
    {
        if((ioreq = ncp->ncp_WritePending[cnt]))
        {
            psdAbortPipe(ncp->ncp_EPOutPipe[cnt]);
            psdWaitPipe(ncp->ncp_EPOutPipe[cnt]);
            ioreq->ios2_Req.io_Error = IOERR_ABORTED;
            ReplyMsg((struct Message *) ioreq);
            ncp->ncp_WritePending[cnt] = NULL;
        }
    }
    if(ncp->ncp_ReadPending)
    {
        psdAbortPipe(ncp->ncp_EPInPipe);
        psdWaitPipe(ncp->ncp_EPInPipe);
        ncp->ncp_ReadPending = NULL;
    }
    ncp->ncp_StateFlags &= ~DDF_ONLINE;
    /* Writes that never reached the phone fail with "out of service".
     * Pending reads stay queued: they will be served after a replug. */
    AbortList(ncp, &ncp->ncp_WriteQueue, NULL, deverror(S2ERR_OUTOFSERVICE, S2WERR_UNIT_OFFLINE));
    Permit();

    nDoEvent(ncp, S2EVENT_OFFLINE);

    KPRINTF(20, ("Worker task ending.\n"));
    nFreeEth(ncp);
}

/*
 * nAllocEth - find the CDC-Data interface and its bulk endpoints, allocate
 * buffers, message ports and USB pipes. On failure everything is undone,
 * the parent is signalled and NULL is returned.
 */
static struct NepClassEth * nAllocEth(struct NepClassEth *ncp)
{
    struct Task *thistask = FindTask(NULL);
    IPTR maxpkt = 0;

    ncp->ncp_ReadBuffer[0] = NULL;
    ncp->ncp_AttachOK = FALSE;
    ncp->ncp_Unit.unit_MsgPort.mp_SigBit = -1;
    ncp->ncp_TaskMsgPort = NULL;

    do
    {
        if(!(ncp->ncp_Base = OpenLibrary("poseidon.library", 4)))
        {
            break;
        }

        /* The data interface is CDC-Data (class 10). Constrain the search so
         * a composite device's other bulk interfaces (MTP, ADB...) are never
         * mistaken for the Ethernet data pipe. */
        ncp->ncp_Interface = NULL;
        do
        {
            ncp->ncp_Interface = psdFindInterface(ncp->ncp_Device, ncp->ncp_Interface,
                                                  IFA_Class, 10,
                                                  TAG_END);
            if(!ncp->ncp_Interface)
            {
                break;
            }
            ncp->ncp_EPIn = psdFindEndpoint(ncp->ncp_Interface, NULL,
                                            EA_IsIn, TRUE,
                                            EA_TransferType, USEAF_BULK,
                                            TAG_END);
            ncp->ncp_EPOut = psdFindEndpoint(ncp->ncp_Interface, NULL,
                                             EA_IsIn, FALSE,
                                             EA_TransferType, USEAF_BULK,
                                             TAG_END);
        } while(!(ncp->ncp_EPOut && ncp->ncp_EPIn));

        if(!ncp->ncp_Interface)
        {
            psdAddErrorMsg(RETURN_FAIL, (STRPTR) libname, (STRPTR) "No CDC-Data interface found!");
            break;
        }

        psdGetAttrs(PGA_ENDPOINT, ncp->ncp_EPOut, EA_MaxPktSize, &maxpkt, TAG_END);
        ncp->ncp_EPOutMaxPkt = maxpkt ? maxpkt : 512;

        ncp->ncp_ReadPending = NULL;
        ncp->ncp_WritePending[0] = NULL;
        ncp->ncp_WritePending[1] = NULL;
        ncp->ncp_ReadBufNum = 0;
        ncp->ncp_WriteBufNum = 0;

        /* One allocation: 2 read slots, 2 write slots, 2 carry slots. */
        if(!(ncp->ncp_ReadBuffer[0] = AllocVec(RNDIS_SLOTSZ * 6, MEMF_PUBLIC|MEMF_CLEAR)))
        {
            break;
        }
        ncp->ncp_ReadBuffer[1]  = ncp->ncp_ReadBuffer[0] + RNDIS_SLOTSZ;
        ncp->ncp_WriteBuffer[0] = ncp->ncp_ReadBuffer[1] + RNDIS_SLOTSZ;
        ncp->ncp_WriteBuffer[1] = ncp->ncp_WriteBuffer[0] + RNDIS_SLOTSZ;
        ncp->ncp_RxCarry        = ncp->ncp_WriteBuffer[1] + RNDIS_SLOTSZ;
        ncp->ncp_RxCarryLen = 0;

        /* The unit's message port receives a signal when the stack queues a
         * write (see cmdWrite() in dev.c). */
        if((ncp->ncp_Unit.unit_MsgPort.mp_SigBit = AllocSignal(-1)) < 0)
        {
            break;
        }
        ncp->ncp_Unit.unit_MsgPort.mp_SigTask = thistask;
        ncp->ncp_Unit.unit_MsgPort.mp_Node.ln_Type = NT_MSGPORT;
        ncp->ncp_Unit.unit_MsgPort.mp_Flags = PA_SIGNAL;

        if((ncp->ncp_TaskMsgPort = CreateMsgPort()))
        {
            if((ncp->ncp_EP0Pipe = psdAllocPipe(ncp->ncp_Device, ncp->ncp_TaskMsgPort, NULL)))
            {
                if((ncp->ncp_EPOutPipe[0] = psdAllocPipe(ncp->ncp_Device, ncp->ncp_TaskMsgPort, ncp->ncp_EPOut)))
                {
                    psdSetAttrs(PGA_PIPE, ncp->ncp_EPOutPipe[0],
                                PPA_NoZeroPktTerm, FALSE,
                                PPA_NakTimeout, TRUE,
                                PPA_NakTimeoutTime, 5000,
                                TAG_END);
                    if((ncp->ncp_EPOutPipe[1] = psdAllocPipe(ncp->ncp_Device, ncp->ncp_TaskMsgPort, ncp->ncp_EPOut)))
                    {
                        psdSetAttrs(PGA_PIPE, ncp->ncp_EPOutPipe[1],
                                    PPA_NoZeroPktTerm, FALSE,
                                    PPA_NakTimeout, TRUE,
                                    PPA_NakTimeoutTime, 5000,
                                    TAG_END);
                        if((ncp->ncp_EPInPipe = psdAllocPipe(ncp->ncp_Device, ncp->ncp_TaskMsgPort, ncp->ncp_EPIn)))
                        {
                            /* Reads wait forever (no NAK timeout) and accept
                             * short transfers. */
                            psdSetAttrs(PGA_PIPE, ncp->ncp_EPInPipe,
                                        PPA_NakTimeout, FALSE,
                                        PPA_AllowRuntPackets, TRUE,
                                        TAG_END);
                            ncp->ncp_Task = thistask;
                            return(ncp);
                        }
                        psdFreePipe(ncp->ncp_EPOutPipe[1]);
                    }
                    psdFreePipe(ncp->ncp_EPOutPipe[0]);
                }
                psdFreePipe(ncp->ncp_EP0Pipe);
            }
            DeleteMsgPort(ncp->ncp_TaskMsgPort);
            ncp->ncp_TaskMsgPort = NULL;
        }
    } while(FALSE);

    /* Failure: undo what was done */
    if(ncp->ncp_Unit.unit_MsgPort.mp_SigBit >= 0)
    {
        Forbid();
        ncp->ncp_Unit.unit_MsgPort.mp_SigTask = NULL;
        ncp->ncp_Unit.unit_MsgPort.mp_Flags = PA_IGNORE;
        Permit();
        FreeSignal((LONG) ncp->ncp_Unit.unit_MsgPort.mp_SigBit);
    }
    if(ncp->ncp_ReadBuffer[0])
    {
        FreeVec(ncp->ncp_ReadBuffer[0]);
        ncp->ncp_ReadBuffer[0] = NULL;
    }
    if(ncp->ncp_Base)
    {
        CloseLibrary(ncp->ncp_Base);
        ncp->ncp_Base = NULL;
    }
    Forbid();
    ncp->ncp_Task = NULL;
    if(ncp->ncp_ReadySigTask)
    {
        Signal(ncp->ncp_ReadySigTask, 1L<<ncp->ncp_ReadySignal);
    }
    /* Task ends right after returning; exec's RemTask() breaks the Forbid. */
    return(NULL);
}

/* nFreeEth - release everything nAllocEth() set up and signal the parent. */
static void nFreeEth(struct NepClassEth *ncp)
{
    struct IOSana2Req *ioreq;

    if(ncp->ncp_AttachOK)
    {
        urndis_halt(ncp);   /* polite goodbye; the phone may already be gone */
        ncp->ncp_AttachOK = FALSE;
    }

    Forbid();
    /* Disable the message port, messages may still be queued */
    ncp->ncp_Unit.unit_MsgPort.mp_SigTask = NULL;
    ncp->ncp_Unit.unit_MsgPort.mp_Flags = PA_IGNORE;
    FreeSignal((LONG) ncp->ncp_Unit.unit_MsgPort.mp_SigBit);
    /* Get rid of all messages that still have appeared here */
    while((ioreq = (struct IOSana2Req *) GetMsg(&ncp->ncp_Unit.unit_MsgPort)))
    {
        ioreq->ios2_Req.io_Error = IOERR_ABORTED;
        ReplyMsg((struct Message *) ioreq);
    }
    Permit();

    psdFreePipe(ncp->ncp_EPInPipe);
    psdFreePipe(ncp->ncp_EPOutPipe[0]);
    psdFreePipe(ncp->ncp_EPOutPipe[1]);
    psdFreePipe(ncp->ncp_EP0Pipe);
    ncp->ncp_EPInPipe = ncp->ncp_EPOutPipe[0] = ncp->ncp_EPOutPipe[1] = ncp->ncp_EP0Pipe = NULL;

    if(ncp->ncp_ReadBuffer[0])
    {
        FreeVec(ncp->ncp_ReadBuffer[0]);
        ncp->ncp_ReadBuffer[0] = NULL;
    }

    DeleteMsgPort(ncp->ncp_TaskMsgPort);
    ncp->ncp_TaskMsgPort = NULL;
    CloseLibrary(ncp->ncp_Base);
    ncp->ncp_Base = NULL;

    Forbid();
    ncp->ncp_Task = NULL;
    if(ncp->ncp_ReadySigTask)
    {
        Signal(ncp->ncp_ReadySigTask, 1L<<ncp->ncp_ReadySignal);
    }
    /* Task ends right after returning, still in Forbid(). */
}

/* nDoEvent - reply pending S2_ONEVENT requests that wait for these events. */
void nDoEvent(struct NepClassEth *ncp, ULONG events)
{
    struct IOSana2Req *worknode, *nextnode;

    KPRINTF(1, ("DoEvent events: 0x%08lx\n", events));

    Forbid();
    worknode = (struct IOSana2Req *) ncp->ncp_EventList.lh_Head;
    while((nextnode = (struct IOSana2Req *) (((struct Node *) worknode)->ln_Succ)))
    {
        if(worknode->ios2_WireError & events)
        {
            Remove(&worknode->ios2_Req.io_Message.mn_Node);
            worknode->ios2_WireError &= events;
            worknode->ios2_Req.io_Message.mn_Node.ln_Type = NT_REPLYMSG;
            ReplyMsg(&worknode->ios2_Req.io_Message);
        }
        worknode = nextnode;
    }
    Permit();
}

/* ---------------------------------------------------------------------- */
/* SANA-II buffer management callbacks                                     */
/* ---------------------------------------------------------------------- */

/*
 * CallCopyFunc - call a SANA-II CopyToBuff/CopyFromBuff function.
 *
 * The network stack hands us these function pointers at OpenDevice() time.
 * On MorphOS they follow the 68k register convention:
 *     BOOL func(to = A0, from = A1, length = D0)
 * so we must not call them as normal C functions. Instead we load the
 * emulated registers and jump through the emulation interface, which works
 * for both real 68k code and native PowerPC code behind a 68k "gate".
 */
static BOOL CallCopyFunc(APTR func, APTR to, APTR from, ULONG len)
{
    REG_A0 = (ULONG) to;
    REG_A1 = (ULONG) from;
    REG_D0 = len;
    return (BOOL) ((*MyEmulHandle->EmulCallDirect68k)(func) != 0);
}

/* ---------------------------------------------------------------------- */
/* Transmit                                                                */
/* ---------------------------------------------------------------------- */

/*
 * nWritePacket - wrap one SANA-II write request into an RNDIS packet message
 * and start the USB bulk OUT transfer. Returns FALSE (with error fields set)
 * if the packet could not be sent; the caller then replies the request.
 *
 * Buffer layout:  [RNDIS packet header 44 bytes][Ethernet header 14][payload]
 */
BOOL nWritePacket(struct NepClassEth *ncp, struct IOSana2Req *ioreq)
{
    ULONG packettype;
    struct EtherPacketHeader *eph;
    UBYTE *copydest;
    ULONG writelen;
    ULONG framelen;
    struct BufMan *bufman;
    struct Sana2PacketTypeStats *stats;
    UBYTE *buf = ncp->ncp_WriteBuffer[ncp->ncp_WriteBufNum];
    LONG encaplen;
    BOOL raw = (ioreq->ios2_Req.io_Flags & SANA2IOF_RAW) ? TRUE : FALSE;

    packettype = ioreq->ios2_PacketType;
    bufman     = ioreq->ios2_BufferManagement;

    /* Length of the Ethernet frame (header included) */
    framelen = ioreq->ios2_DataLength + (raw ? 0 : sizeof(struct EtherPacketHeader));

    /* RNDIS header first */
    encaplen = urndis_encap(ncp, buf, framelen);
    copydest = buf + encaplen;
    writelen = encaplen + framelen;
    eph = (struct EtherPacketHeader *) copydest;

    /* Cooked (non-raw) write: we build the Ethernet header ourselves. */
    if(!raw)
    {
        UWORD cnt;
        for(cnt = 0; cnt < ETHER_ADDR_SIZE; cnt++)
        {
            eph->eph_Dest[cnt] = ioreq->ios2_DstAddr[cnt];
            eph->eph_Src[cnt]  = ncp->ncp_MacAddress[cnt];
        }
        eph->eph_Type = BE2WORD(packettype);
        copydest += sizeof(struct EtherPacketHeader);
    }

    /* Let the network stack copy the payload into our buffer. */
    if(!CallCopyFunc(bufman->bm_CopyFromBuf, copydest, ioreq->ios2_Data, ioreq->ios2_DataLength))
    {
        KPRINTF(10, ("writepacket: copyfrom returned failure!\n"));
        nDoEvent(ncp, S2EVENT_ERROR|S2EVENT_TX|S2EVENT_BUFF);
        ioreq->ios2_DataLength   = 0;
        ioreq->ios2_Req.io_Error = S2ERR_NO_RESOURCES;
        ioreq->ios2_WireError    = S2WERR_BUFF_ERROR;
        return FALSE;
    }

    /*
     * Point-to-point fix-up (see nReadPacket()): every unicast frame on this
     * link can only be meant for the phone, so always address it to the
     * phone's CURRENT MAC. After a replug Android uses a new MAC, while the
     * network stack's ARP cache still holds the old one; without this the
     * phone silently drops everything we send until the interface is
     * restarted by hand.
     */
    if(ncp->ncp_PeerValid && !(eph->eph_Dest[0] & 1))
    {
        CopyMem(ncp->ncp_PeerAddress, eph->eph_Dest, ETHER_ADDR_SIZE);
    }

    /*
     * If the transfer is an exact multiple of the USB packet size, the
     * receiver needs a zero-length packet to see the end. Some phone USB
     * controllers handle that badly, so (like Linux) we append one padding
     * byte instead. The RNDIS length fields are not changed; the phone
     * simply ignores the extra byte.
     */
    if((writelen % ncp->ncp_EPOutMaxPkt) == 0)
    {
        buf[writelen++] = 0;
    }

    KPRINTF(5, ("PktOut[%ld] %ld\n", ncp->ncp_WriteBufNum, writelen));
    DB(if(writelen < 128) dumpmem(buf, writelen));

    ncp->ncp_WritePending[ncp->ncp_WriteBufNum] = ioreq;
    psdSendPipe(ncp->ncp_EPOutPipe[ncp->ncp_WriteBufNum], buf, writelen);
    ncp->ncp_WriteBufNum ^= 1;

    /* Update statistics */
    stats = FindPacketTypeStats(ncp, packettype);
    if(stats)
    {
        stats->PacketsSent++;
        stats->BytesSent += framelen;
    }
    ncp->ncp_DeviceStats.PacketsSent++;

    return TRUE;
}

/* ---------------------------------------------------------------------- */
/* Receive                                                                 */
/* ---------------------------------------------------------------------- */

/*
 * nReadIOReq - offer one received frame to one pending read request.
 * Returns the updated flags (DROPPED cleared if the request took it).
 */
static UWORD nReadIOReq(struct NepClassEth *ncp, struct EtherPacketHeader *eph, UWORD datasize, struct IOSana2Req *ioreq, UWORD flags)
{
    UBYTE *copyfrom;
    UWORD cnt;
    struct BufMan *bufman = (struct BufMan *) ioreq->ios2_BufferManagement;

    /* Raw read: hand over the whole frame including the Ethernet header. */
    if(ioreq->ios2_Req.io_Flags & SANA2IOF_RAW)
    {
        copyfrom = (UBYTE *) eph;
        datasize += sizeof(struct EtherPacketHeader);
    } else {
        copyfrom = (UBYTE *) (eph + 1);
    }

    /* Fill in enough of the request so the packet filter can look at it. */
    ioreq->ios2_PacketType = BE2WORD(eph->eph_Type);
    for(cnt = 0; cnt < ETHER_ADDR_SIZE; cnt++)
    {
        ioreq->ios2_SrcAddr[cnt] = eph->eph_Src[cnt];
        ioreq->ios2_DstAddr[cnt] = eph->eph_Dest[cnt];
    }
    ioreq->ios2_DataLength = datasize;

    /* Packet filter hook (SANA-II V2). CallHookPkt() handles 68k and PPC hooks. */
    if((flags & PACKETFILTER) && bufman->bm_PacketFilter &&
       (!CallHookPkt((struct Hook *) bufman->bm_PacketFilter, ioreq, copyfrom)))
    {
        return flags;
    }

    /* Multicast / broadcast flags */
    if(ioreq->ios2_DstAddr[0] & 1)
    {
        static const UBYTE bcast[ETHER_ADDR_SIZE] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
        if(memcmp(bcast, ioreq->ios2_DstAddr, ETHER_ADDR_SIZE) == 0)
        {
            ioreq->ios2_Req.io_Flags |= SANA2IOF_BCAST;
        } else {
            ioreq->ios2_Req.io_Flags |= SANA2IOF_MCAST;
        }
    }

    /* Copy the data into the stack's buffer */
    if(CallCopyFunc(bufman->bm_CopyToBuf, ioreq->ios2_Data, copyfrom, ioreq->ios2_DataLength))
    {
        flags &= ~DROPPED;
    } else {
        nDoEvent(ncp, S2EVENT_ERROR|S2EVENT_RX|S2EVENT_BUFF);
        ioreq->ios2_DataLength   = 0;
        ioreq->ios2_Req.io_Error = S2ERR_NO_RESOURCES;
        ioreq->ios2_WireError    = S2WERR_BUFF_ERROR;
    }

    /* Pull the request off its list and reply it */
    Forbid();
    Remove((struct Node *) ioreq);
    Permit();
    ReplyMsg((struct Message *) ioreq);
    return flags;
}

/*
 * nReadPacket - distribute one received Ethernet frame to the readers.
 * SANA-II requires offering it to every opener (BufMan); if nobody wants it,
 * an S2_READORPHAN request gets it.
 */
BOOL nReadPacket(struct NepClassEth *ncp, UBYTE *pktptr, ULONG pktlen)
{
    struct EtherPacketHeader *eph;
    struct BufMan *bufman;
    struct IOSana2Req *worknode, *nextnode;
    struct Sana2PacketTypeStats *stats;
    UWORD flags;
    UWORD datasize;
    UWORD ethtype;

    KPRINTF(5, ("PktIn %ld\n", pktlen));

    if(pktlen < sizeof(struct EtherPacketHeader))
    {
        ncp->ncp_DeviceStats.BadData++;
        return FALSE;
    }

    ncp->ncp_DeviceStats.PacketsReceived++;

    eph = (struct EtherPacketHeader *) pktptr;
    ethtype = BE2WORD(eph->eph_Type);

    /*
     * Point-to-point fix-ups. The only other station on a USB tethering link
     * is the phone, so:
     *  1. Learn the phone's MAC from the source address of what it sends.
     *     nWritePacket() uses it for all outgoing unicast frames.
     *  2. Unicast frames from the phone are for us, whatever destination MAC
     *     the phone put in (e.g. the new random "host" MAC of a new session):
     *     rewrite it to the address the network stack knows, so the stack
     *     does not drop the frame.
     */
    if(!(eph->eph_Src[0] & 1) && memcmp(eph->eph_Src, ncp->ncp_MacAddress, ETHER_ADDR_SIZE))
    {
        if(!ncp->ncp_PeerValid || memcmp(eph->eph_Src, ncp->ncp_PeerAddress, ETHER_ADDR_SIZE))
        {
            CopyMem(eph->eph_Src, ncp->ncp_PeerAddress, ETHER_ADDR_SIZE);
            ncp->ncp_PeerValid = TRUE;
            psdAddErrorMsg(RETURN_OK, (STRPTR) libname,
                           (STRPTR) "Phone MAC is %02lx:%02lx:%02lx:%02lx:%02lx:%02lx.",
                           (ULONG) eph->eph_Src[0], (ULONG) eph->eph_Src[1], (ULONG) eph->eph_Src[2],
                           (ULONG) eph->eph_Src[3], (ULONG) eph->eph_Src[4], (ULONG) eph->eph_Src[5]);
        }
    }
    if(!(eph->eph_Dest[0] & 1))
    {
        CopyMem(ncp->ncp_MacAddress, eph->eph_Dest, ETHER_ADDR_SIZE);
    }
    stats = FindPacketTypeStats(ncp, (ULONG) ethtype);
    flags = DROPPED|PACKETFILTER;

    datasize = pktlen - sizeof(struct EtherPacketHeader);

    if(pktlen <= ETHER_MAX_LEN)
    {
        if(stats)
        {
            stats->PacketsReceived++;
            stats->BytesReceived += datasize;
        }

        Forbid();
        bufman = (struct BufMan *) ncp->ncp_BufManList.lh_Head;
        while(((struct Node *) bufman)->ln_Succ)
        {
            worknode = (struct IOSana2Req *) bufman->bm_RXQueue.lh_Head;
            while((nextnode = (struct IOSana2Req *) (((struct Node *) worknode)->ln_Succ)))
            {
                /* Type match; 802.3 length-style frames (type < 1500) match
                 * any reader that asked for an 802.3 type. */
                if((worknode->ios2_PacketType == ethtype) ||
                   ((ethtype < 1500) && (worknode->ios2_PacketType < 1500)))
                {
                    flags = nReadIOReq(ncp, eph, datasize, worknode, flags);
                    break;  /* one request per opener */
                }
                worknode = nextnode;
            }
            bufman = (struct BufMan *) (((struct Node *) bufman)->ln_Succ);
        }
        Permit();

        if(!(flags & DROPPED))
        {
            return TRUE;
        }

        /* Nobody wanted it: try a pending orphan read (no packet filter). */
        Forbid();
        worknode = (struct IOSana2Req *) ncp->ncp_OrphanQueue.lh_Head;
        if((nextnode = (struct IOSana2Req *) (((struct Node *) worknode)->ln_Succ)))
        {
            nReadIOReq(ncp, eph, datasize, worknode, 0);
            Permit();
            return TRUE;
        }
        Permit();
    } else {
        KPRINTF(20, ("Pktlen %ld invalid!\n", pktlen));
        ncp->ncp_DeviceStats.BadData++;
    }

    ncp->ncp_DeviceStats.UnknownTypesReceived++;
    if(stats)
    {
        stats->PacketsDropped++;
    }
    nDoEvent(ncp, S2EVENT_RX);
    return FALSE;
}
