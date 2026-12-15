/*
 * Copyright (c) 2026 ProtMonster (Bertold Mayer)
 * Licence: MIT (see LICENSE). Provided "as is", without warranty of any kind.
 */

/*
 * lib.c - MorphOS library glue for rndis.class.
 *
 * This file is new (MorphOS-specific). It replaces the AROS build system's
 * automatically generated library skeleton.
 *
 * How a MorphOS shared library works, in short:
 *   - The binary contains a "Resident" structure (ROMTag). When Poseidon calls
 *     OpenLibrary("rndis.class"), exec finds the ROMTag and calls LibInit().
 *   - LibInit() builds the library base with MakeLibrary() from a table of
 *     function pointers (the "jump table") and registers it with AddLibrary().
 *   - Callers invoke the functions through the jump table. MorphOS keeps the
 *     classic 68k register calling convention for library calls, so a native
 *     PowerPC function does not get normal C arguments: it reads them from the
 *     emulated 68k registers REG_D0, REG_A0, REG_A6 (= library base), etc.
 *     The FUNCARRAY_32BIT_NATIVE marker at the start of the table tells exec
 *     that the entries are native PowerPC functions.
 *
 * Function order is fixed by the Poseidon class interface (usbclass_lib.fd):
 *   -6 Open, -12 Close, -18 Expunge, -24 Reserved,
 *   -30 usbAttemptInterfaceBinding(a0)   -36 usbReleaseInterfaceBinding(a0)
 *   -42 usbAttemptDeviceBinding(a0)      -48 usbReleaseDeviceBinding(a0)
 *   -54 usbForceInterfaceBinding(a0)     -60 usbForceDeviceBinding(a0)
 *   -66 usbGetAttrsA(d0/a0/a1)           -72 usbSetAttrsA(d0/a0/a1)
 *   -78 usbDoMethodA(d0/a1)
 */

#include "rndis.class.h"

/* Global library bases, used by the proto/inline call macros everywhere. */
struct ExecBase *SysBase    = NULL;
struct Library  *UtilityBase = NULL;

const char libname[] = CLASS_NAME;
static const char libidstring[] = "$VER: " VERSION_STRING "\r\n";

/*
 * Safety net: if someone tries to run the .class file from the Shell, this is
 * the code that gets executed. It must be the first function in the binary,
 * which is why lib.c is linked first and compiled with -fno-toplevel-reorder.
 */
LONG LibNoExecute(void)
{
    return -1;
}

/* Tells the MorphOS loader that this binary uses the native ABox ABI. */
const ULONG __abox__ = 1;

/* Forward declarations of the jump table entries */
static struct NepEthBase *LibInit(struct NepEthBase *dummy, BPTR seglist, struct ExecBase *sysbase);
static struct NepEthBase *LibOpen(void);
static BPTR  LibClose(void);
static BPTR  LibExpunge(void);
static ULONG LibReserved(void);
static APTR  LIB_usbAttemptInterfaceBinding(void);
static void  LIB_usbReleaseInterfaceBinding(void);
static APTR  LIB_usbAttemptDeviceBinding(void);
static void  LIB_usbReleaseDeviceBinding(void);
static APTR  LIB_usbForceInterfaceBinding(void);
static APTR  LIB_usbForceDeviceBinding(void);
static LONG  LIB_usbGetAttrsA(void);
static LONG  LIB_usbSetAttrsA(void);
static IPTR  LIB_usbDoMethodA(void);

static const APTR LibVectors[] =
{
    (APTR) FUNCARRAY_32BIT_NATIVE,
    (APTR) LibOpen,
    (APTR) LibClose,
    (APTR) LibExpunge,
    (APTR) LibReserved,
    (APTR) LIB_usbAttemptInterfaceBinding,
    (APTR) LIB_usbReleaseInterfaceBinding,
    (APTR) LIB_usbAttemptDeviceBinding,
    (APTR) LIB_usbReleaseDeviceBinding,
    (APTR) LIB_usbForceInterfaceBinding,
    (APTR) LIB_usbForceDeviceBinding,
    (APTR) LIB_usbGetAttrsA,
    (APTR) LIB_usbSetAttrsA,
    (APTR) LIB_usbDoMethodA,
    (APTR) -1
};

/* The ROMTag. RTF_PPC: LibInit is native PowerPC code. RTF_EXTENDED: the
 * rt_Revision/rt_Tags fields at the end are valid. */
const struct Resident ROMTag __attribute__((used)) =
{
    RTC_MATCHWORD,
    (struct Resident *) &ROMTag,
    (APTR) (&ROMTag + 1),
    RTF_PPC | RTF_EXTENDED,
    VERSION_NUMBER,
    NT_LIBRARY,
    0,
    (char *) libname,
    (char *) &libidstring[6],      /* skip the "$VER: " prefix */
    (APTR) LibInit,
    REVISION_NUMBER,
    NULL
};

/* ---------------------------------------------------------------------- */
/* Standard library functions                                              */
/* ---------------------------------------------------------------------- */

/*
 * LibInit - called once, by exec, when the library is loaded from disk.
 * With RTF_PPC and no RTF_AUTOINIT, MorphOS passes normal C arguments.
 * Runs in Forbid() state: keep it short, no waiting.
 */
static struct NepEthBase *LibInit(struct NepEthBase *dummy, BPTR seglist, struct ExecBase *sysbase)
{
    struct NepEthBase *nh;
    struct NepClassEth *ncp;

    (void) dummy;
    SysBase = sysbase;

    if(!(UtilityBase = OpenLibrary("utility.library", 39)))
    {
        return NULL;
    }

    nh = (struct NepEthBase *) MakeLibrary((APTR) LibVectors, NULL, NULL,
                                           sizeof(struct NepEthBase), 0);
    if(!nh)
    {
        CloseLibrary(UtilityBase);
        UtilityBase = NULL;
        return NULL;
    }

    nh->nh_Library.lib_Node.ln_Type = NT_LIBRARY;
    nh->nh_Library.lib_Node.ln_Name = (char *) libname;
    nh->nh_Library.lib_Flags        = LIBF_SUMUSED | LIBF_CHANGED;
    nh->nh_Library.lib_Version      = VERSION_NUMBER;
    nh->nh_Library.lib_Revision     = REVISION_NUMBER;
    nh->nh_Library.lib_IdString     = (char *) &libidstring[6];
    nh->nh_SegList = seglist;
    NewList(&nh->nh_Units);

    /* The dummy unit only carries the default configuration. */
    ncp = &nh->nh_DummyNCP;
    ncp->ncp_ClsBase = nh;
    ncp->ncp_CDC = AllocVec(sizeof(struct ClsDevCfg), MEMF_PUBLIC|MEMF_CLEAR);
    ncp->ncp_UsingDefaultCfg = TRUE;

    /* Create the SANA-II device that the network stack will open. */
    nh->nh_DevBase = devCreate(nh);

    if(!ncp->ncp_CDC || !nh->nh_DevBase)
    {
        KPRINTF(20, ("LibInit failed (cdc=%08lx dev=%08lx)\n", ncp->ncp_CDC, nh->nh_DevBase));
        if(nh->nh_DevBase)
        {
            Remove(&nh->nh_DevBase->np_Library.lib_Node);
            FreeMem((UBYTE *) nh->nh_DevBase - nh->nh_DevBase->np_Library.lib_NegSize,
                    nh->nh_DevBase->np_Library.lib_NegSize + nh->nh_DevBase->np_Library.lib_PosSize);
        }
        if(ncp->ncp_CDC)
        {
            FreeVec(ncp->ncp_CDC);
        }
        FreeMem((UBYTE *) nh - nh->nh_Library.lib_NegSize,
                nh->nh_Library.lib_NegSize + nh->nh_Library.lib_PosSize);
        CloseLibrary(UtilityBase);
        UtilityBase = NULL;
        return NULL;
    }

    AddLibrary(&nh->nh_Library);
    KPRINTF(10, ("LibInit ok, base %08lx, device %08lx\n", nh, nh->nh_DevBase));
    return nh;
}

/* LibOpen - every OpenLibrary() call. Base pointer arrives in A6. */
static struct NepEthBase *LibOpen(void)
{
    struct NepEthBase *nh = (struct NepEthBase *) REG_A6;

    nh->nh_Library.lib_OpenCnt++;
    nh->nh_Library.lib_Flags &= ~LIBF_DELEXP;
    return nh;
}

/*
 * DoExpunge - try to unload the class. Only possible when nobody has the
 * library open AND the network stack has closed usbrndis.device (the class
 * itself holds one "open" on the device, hence the "== 1" check).
 */
static BPTR DoExpunge(struct NepEthBase *nh)
{
    struct NepEthDevBase *db = nh->nh_DevBase;
    struct NepClassEth *ncp;
    BPTR seglist;

    if(nh->nh_Library.lib_OpenCnt || (db->np_Library.lib_OpenCnt != 1))
    {
        nh->nh_Library.lib_Flags |= LIBF_DELEXP;
        return 0;
    }

    /* Refuse while any worker task is still alive (phone still bound). */
    ncp = (struct NepClassEth *) nh->nh_Units.lh_Head;
    while(ncp->ncp_Unit.unit_MsgPort.mp_Node.ln_Succ)
    {
        if(ncp->ncp_Task)
        {
            nh->nh_Library.lib_Flags |= LIBF_DELEXP;
            return 0;
        }
        ncp = (struct NepClassEth *) ncp->ncp_Unit.unit_MsgPort.mp_Node.ln_Succ;
    }

    /* Free all unit structures */
    while((ncp = (struct NepClassEth *) RemHead(&nh->nh_Units)))
    {
        FreeVec(ncp->ncp_CDC);
        FreeVec(ncp);
    }
    FreeVec(nh->nh_DummyNCP.ncp_CDC);

    /* Remove and free the device base */
    Remove(&db->np_Library.lib_Node);
    FreeMem((UBYTE *) db - db->np_Library.lib_NegSize,
            db->np_Library.lib_NegSize + db->np_Library.lib_PosSize);
    nh->nh_DevBase = NULL;

    CloseLibrary(UtilityBase);
    UtilityBase = NULL;

    /* Remove and free the class base */
    seglist = nh->nh_SegList;
    Remove(&nh->nh_Library.lib_Node);
    FreeMem((UBYTE *) nh - nh->nh_Library.lib_NegSize,
            nh->nh_Library.lib_NegSize + nh->nh_Library.lib_PosSize);

    KPRINTF(5, ("expunged\n"));
    return seglist;
}

static BPTR LibClose(void)
{
    struct NepEthBase *nh = (struct NepEthBase *) REG_A6;

    if(--nh->nh_Library.lib_OpenCnt == 0)
    {
        if(nh->nh_Library.lib_Flags & LIBF_DELEXP)
        {
            return DoExpunge(nh);
        }
    }
    return 0;
}

static BPTR LibExpunge(void)
{
    struct NepEthBase *nh = (struct NepEthBase *) REG_A6;
    return DoExpunge(nh);
}

static ULONG LibReserved(void)
{
    return 0;
}

/* ---------------------------------------------------------------------- */
/* Poseidon class interface: thin wrappers that pick the arguments out of  */
/* the emulated 68k registers and call the real code in rndis.class.c.     */
/* ---------------------------------------------------------------------- */

static APTR LIB_usbAttemptInterfaceBinding(void)
{
    struct NepEthBase *nh = (struct NepEthBase *) REG_A6;
    return nAttemptInterfaceBinding(nh, (struct PsdInterface *) REG_A0);
}

static void LIB_usbReleaseInterfaceBinding(void)
{
    struct NepEthBase *nh = (struct NepEthBase *) REG_A6;
    nReleaseInterfaceBinding(nh, (struct NepClassEth *) REG_A0);
}

/* We only ever bind to interfaces, never to a whole device. */
static APTR LIB_usbAttemptDeviceBinding(void)
{
    return NULL;
}

static void LIB_usbReleaseDeviceBinding(void)
{
}

static APTR LIB_usbForceInterfaceBinding(void)
{
    struct NepEthBase *nh = (struct NepEthBase *) REG_A6;
    return nForceInterfaceBinding(nh, (struct PsdInterface *) REG_A0);
}

static APTR LIB_usbForceDeviceBinding(void)
{
    return NULL;
}

static LONG LIB_usbGetAttrsA(void)
{
    struct NepEthBase *nh = (struct NepEthBase *) REG_A6;
    return nGetAttrs(nh, (ULONG) REG_D0, (APTR) REG_A0, (struct TagItem *) REG_A1);
}

static LONG LIB_usbSetAttrsA(void)
{
    return 0;
}

static IPTR LIB_usbDoMethodA(void)
{
    struct NepEthBase *nh = (struct NepEthBase *) REG_A6;
    return nDoMethod(nh, (ULONG) REG_D0, (IPTR *) REG_A1);
}
