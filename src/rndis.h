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
 * rndis.h - data structures of the RNDIS class and its SANA-II device.
 *
 * Object model (think of it as classes in OOP terms):
 *
 *   struct NepEthBase     - the "rndis.class" library itself (one instance).
 *                           Owns the list of units and the device base.
 *   struct NepEthDevBase  - the "usbrndis.device" SANA-II device (one instance),
 *                           created in memory by the class at load time.
 *   struct NepClassEth    - one unit = one connected phone. Holds the USB
 *                           pipes, buffers, SANA-II request queues and stats.
 *                           Units are kept after unplugging so the network
 *                           stack can keep its device open; a replugged phone
 *                           gets the same unit back (matched by USB ID string).
 */

#ifndef RNDIS_H
#define RNDIS_H

#include <exec/devices.h>
#include <devices/sana2.h>
#include <devices/sana2specialstats.h>
#include <stdint.h>

/* Unit state flags (ncp_StateFlags) */
#define DDF_CONFIGURED (1<<2)  /* station address is configured (S2_CONFIGINTERFACE) */
#define DDF_ONLINE     (1<<3)  /* device is online */
#define DDF_OFFLINE    (1<<4)  /* device was put offline by the user/stack */

/* Flags used while handing a received packet to the readers */
#define DROPPED        (1<<0)  /* nobody took the packet (yet) */
#define PACKETFILTER   (1<<1)  /* call the reader's packet filter hook */

/* Ethernet constants */
#define ETHER_ADDR_SIZE 6
#define ETHER_MIN_LEN  60           /* smallest frame without CRC */
#define ETHER_MAX_LEN  1536         /* upper sanity limit for received frames */
#define ETHERPKT_SIZE  1500         /* MTU: payload without Ethernet header */
#define RAWPKT_SIZE    1514         /* payload + 14-byte Ethernet header */

/* Per-class configuration (reserved for a future preferences GUI). */
struct ClsDevCfg
{
    ULONG cdc_ChunkID;
    ULONG cdc_Length;
    ULONG cdc_DefaultUnit;                 /* first unit number to hand out */
    UBYTE cdc_MACAddress[ETHER_ADDR_SIZE];
};

/* Ethernet frame header as it appears on the wire (big-endian type field). */
struct EtherPacketHeader
{
    UBYTE       eph_Dest[ETHER_ADDR_SIZE]; /* 0  destination address */
    UBYTE       eph_Src[ETHER_ADDR_SIZE];  /* 6  source address */
    UWORD       eph_Type;                  /* 12 EtherType, e.g. 0x0800 = IPv4 */
} __attribute__((packed));

/* One buffer manager per OpenDevice() caller (SANA-II requirement).
 * The copy functions come from the opener's tag list and are 68k-ABI
 * functions (see CallCopyFunc() in rndis.class.c). */
struct BufMan
{
    struct Node bm_Node;
    APTR        bm_DMACopyFromBuf32;
    APTR        bm_CopyFromBuf;
    APTR        bm_DMACopyToBuf32;
    APTR        bm_CopyToBuf;
    APTR        bm_PacketFilter;          /* struct Hook * or NULL */
    struct List bm_RXQueue;               /* pending CMD_READ requests */
};

/* Multicast address range record */
struct MulticastAddressRange
{
    struct Node mar_Node;
    ULONG       mar_UseCount;
    UBYTE       mar_LowerAddr[ETHER_ADDR_SIZE];
    UBYTE       mar_UpperAddr[ETHER_ADDR_SIZE];
};

/* Statistics for one tracked packet type (S2_TRACKTYPE) */
struct PacketTypeStats
{
    struct Node pts_Node;
    ULONG       pts_PacketType;
    struct Sana2PacketTypeStats pts_Stats;
};

/* The SANA-II device base ("usbrndis.device") */
struct NepEthDevBase
{
    struct Library      np_Library;       /* standard library header */
    UWORD               np_Flags;
    BPTR                np_SegList;       /* unused: the class owns the code */
    struct NepEthBase  *np_ClsBase;       /* back-link to the class base */
};

/* One unit = one phone */
struct NepClassEth
{
    struct Unit         ncp_Unit;         /* MUST be first: io_Unit points here */
    ULONG               ncp_UnitNo;       /* SANA-II unit number */
    ULONG               ncp_OpenFlags;    /* flags of OpenDevice() callers */
    struct NepEthBase  *ncp_ClsBase;      /* class base */
    struct Library     *ncp_Base;         /* poseidon.library base (task-local open) */
    struct PsdDevice   *ncp_Device;       /* the USB device (phone) */
    struct PsdInterface *ncp_CtrlInterface; /* RNDIS control interface we bound to */
    ULONG               ncp_CtrlIfNum;    /* its bInterfaceNumber (for control requests) */
    struct PsdInterface *ncp_Interface;   /* CDC-Data interface with the bulk endpoints */
    struct Task        *ncp_ReadySigTask; /* task to signal when the subtask is up/down */
    LONG                ncp_ReadySignal;  /* signal bit used for that */
    struct Task        *ncp_Task;         /* our worker subtask (NULL = not running) */
    struct MsgPort     *ncp_TaskMsgPort;  /* reply port for USB pipes */
    BOOL                ncp_AttachOK;     /* RNDIS handshake succeeded */
    char                ncp_TaskName[64]; /* name of the worker task (must outlive it) */

    struct PsdPipe     *ncp_EP0Pipe;      /* control pipe (endpoint 0) */
    struct PsdEndpoint *ncp_EPOut;        /* bulk OUT endpoint */
    struct PsdPipe     *ncp_EPOutPipe[2]; /* two OUT pipes: double-buffered sending */
    ULONG               ncp_EPOutMaxPkt;  /* wMaxPacketSize of the OUT endpoint */
    struct PsdEndpoint *ncp_EPIn;         /* bulk IN endpoint */
    struct PsdPipe     *ncp_EPInPipe;     /* IN pipe */
    UWORD               ncp_UnitProdID;
    UWORD               ncp_UnitVendorID;

    struct List         ncp_BufManList;   /* one BufMan per opener */
    struct List         ncp_EventList;    /* pending S2_ONEVENT requests */
    struct List         ncp_TrackList;    /* tracked packet types */
    struct List         ncp_Multicasts;   /* multicast ranges */
    UBYTE               ncp_MacAddress[ETHER_ADDR_SIZE]; /* current MAC */
    UBYTE               ncp_ROMAddress[ETHER_ADDR_SIZE]; /* MAC reported by the phone */
    UBYTE               ncp_PeerAddress[ETHER_ADDR_SIZE]; /* the phone's own MAC (learned) */
    BOOL                ncp_PeerValid;    /* ncp_PeerAddress is known for this session */
    ULONG               ncp_StateFlags;

    ULONG               ncp_Retries;
    ULONG               ncp_BadMulticasts;

    UBYTE              *ncp_ReadBuffer[2];  /* double-buffered receive */
    UBYTE              *ncp_WriteBuffer[2]; /* double-buffered transmit */
    UBYTE              *ncp_RxCarry;        /* incomplete RNDIS message kept for the next read */
    LONG                ncp_RxCarryLen;

    UWORD               ncp_ReadBufNum;
    UWORD               ncp_WriteBufNum;

    struct Sana2DeviceStats ncp_DeviceStats;
    struct Sana2PacketTypeStats *ncp_TypeStats2048; /* IPv4 stats cache */
    struct Sana2PacketTypeStats *ncp_TypeStats2054; /* ARP stats cache */

    UBYTE              *ncp_ReadPending;      /* buffer of the read in flight */
    struct IOSana2Req  *ncp_WritePending[2];  /* writes in flight */
    struct List         ncp_OrphanQueue;      /* S2_READORPHAN requests */
    struct List         ncp_WriteQueue;       /* queued CMD_WRITE requests */

    UBYTE               ncp_DevIDString[128]; /* Poseidon's unique device ID */

    BOOL                ncp_UsingDefaultCfg;
    struct ClsDevCfg   *ncp_CDC;

    /* RNDIS protocol state */
    uint32_t            sc_filter;        /* OID_GEN_CURRENT_PACKET_FILTER value */
    uint32_t            sc_lim_pktsz;     /* max packet size reported by the phone */
    uint32_t            sc_rid;           /* next control request ID */
};

/* The class library base ("rndis.class") */
struct NepEthBase
{
    struct Library      nh_Library;       /* standard library header */
    UWORD               nh_Flags;
    BPTR                nh_SegList;       /* our code segment, returned on expunge */
    struct NepEthDevBase *nh_DevBase;     /* the SANA-II device we created */
    struct List         nh_Units;         /* list of NepClassEth (all units ever seen) */
    struct NepClassEth  nh_DummyNCP;      /* holds the default configuration */
};

#endif /* RNDIS_H */
