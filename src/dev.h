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
 * dev.h - SANA-II device ("usbrndis.device") internals.
 */

#ifndef RNDIS_DEV_H
#define RNDIS_DEV_H

/* Pack an exec error and a SANA-II wire error into one value:
 * low byte = io_Error, upper bits = ios2_WireError. */
#define deverror(ioerr,wireerr) (((wireerr) << 8) | ((ioerr) & 0xff))

/* Command handler return codes */
#define RC_OK         0     /* reply the request with success */
#define RC_DONTREPLY  -1    /* request was queued; do not reply now */

struct NepClassEth;
struct NepEthBase;
struct BufMan;

LONG AbortReq(struct NepClassEth *ncp, struct List *list, struct IOSana2Req *ioreq);
void TermIO(struct NepClassEth *ncp, struct IOSana2Req *ioreq);
void AbortList(struct NepClassEth *ncp, struct List *list, struct BufMan *bufman, WORD error);
void AbortRW(struct NepClassEth *ncp, struct BufMan *bufman, WORD error);
struct Sana2PacketTypeStats * FindPacketTypeStats(struct NepClassEth *ncp, ULONG packettype);
WORD AddMCastRange(struct NepClassEth *ncp, struct IOSana2Req *ioreq, UBYTE *lower, UBYTE *upper);
WORD DelMCastRange(struct NepClassEth *ncp, struct IOSana2Req *ioreq, UBYTE *lower, UBYTE *upper);
WORD cmdNSDeviceQuery(struct NepClassEth *ncp, struct IOStdReq *ioreq);

/* Layout of the NSCMD_DEVICEQUERY answer (New Style Device standard) */
struct my_NSDeviceQueryResult
{
    ULONG   DevQueryFormat;         /* this is type 0 */
    ULONG   SizeAvailable;          /* bytes available */
    UWORD   DeviceType;             /* what the device does */
    UWORD   DeviceSubType;          /* depends on the main type */
    const UWORD *SupportedCommands; /* 0 terminated list of commands */
};

#endif /* RNDIS_DEV_H */
