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
 * rndis.class.h - common include file for all source files of rndis.class.
 */

#ifndef RNDIS_CLASS_H
#define RNDIS_CLASS_H

/* Version information (shown by the "version" command and in Trident) */
#define VERSION_NUMBER   1
#define REVISION_NUMBER  1
#define VERSION_DATE     "15.12.2026"
#define CLASS_NAME       "rndis.class"
#define DEVNAME          "usbrndis.device"
#define VERSION_STRING   CLASS_NAME " 1.1 (" VERSION_DATE ") MorphOS port of the AROS RNDIS class"

/*
 * Poseidon's inline call macros normally use a global called "PsdBase".
 * The original AROS code opens poseidon.library into a local (or macro)
 * variable named "ps" wherever it needs it, so we tell the MorphOS headers
 * to use that name instead. This keeps the ported code almost unchanged.
 */
#define POSEIDON_BASE_NAME ps

#include <exec/types.h>
#include <exec/lists.h>
#include <exec/memory.h>
#include <exec/libraries.h>
#include <exec/devices.h>
#include <exec/io.h>
#include <exec/ports.h>
#include <exec/errors.h>
#include <exec/resident.h>
#include <exec/execbase.h>
#include <exec/tasks.h>
#include <exec/alerts.h>
#include <dos/dos.h>
#include <utility/utility.h>
#include <utility/hooks.h>
#include <utility/tagitem.h>

#include <devices/usb.h>
#include <devices/usbhardware.h>
/* MorphOS warns that NSD is discouraged; we only answer NSCMD_DEVICEQUERY
 * for tools that ask, so silence that one warning. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcpp"
#include <devices/newstyle.h>
#pragma GCC diagnostic pop
#include <libraries/usbclass.h>
#include <libraries/poseidon.h>

#include <proto/exec.h>
#include <proto/utility.h>
#include <proto/poseidon.h>

#include <emul/emulinterface.h>
#include <emul/emulregs.h>

#include <string.h>
#include <stddef.h>

#include "compat.h"
#include "debug.h"
#include "if_urndisreg.h"
#include "rndis.h"
#include "dev.h"

/* Library bases shared by all source files (set in lib.c) */
extern struct ExecBase *SysBase;
extern struct Library  *UtilityBase;

/* Name used as "origin" in Poseidon log messages */
extern const char libname[];

/* --- rndis.class.c: USB binding, worker task, packet I/O --- */
struct NepClassEth * nAllocUnit(struct NepEthBase *nh, CONST_STRPTR devidstr, ULONG unitno);
struct NepClassEth * nAttemptInterfaceBinding(struct NepEthBase *nh, struct PsdInterface *pif);
struct NepClassEth * nForceInterfaceBinding(struct NepEthBase *nh, struct PsdInterface *pif);
void nReleaseInterfaceBinding(struct NepEthBase *nh, struct NepClassEth *ncp);
LONG nGetAttrs(struct NepEthBase *nh, ULONG type, APTR usbstruct, struct TagItem *tags);
IPTR nDoMethod(struct NepEthBase *nh, ULONG methodid, IPTR *methoddata);

void nDoEvent(struct NepClassEth *ncp, ULONG events);
BOOL nWritePacket(struct NepClassEth *ncp, struct IOSana2Req *ioreq);
BOOL nReadPacket(struct NepClassEth *ncp, UBYTE *pktptr, ULONG len);

/* --- if_urndis.c: RNDIS protocol --- */
uint32_t urndis_ctrl_init(struct NepClassEth *ncp);
BOOL urndis_attach(struct NepClassEth *ncp);
void urndis_halt(struct NepClassEth *ncp);
LONG urndis_encap(struct NepClassEth *ncp, UBYTE *m, LONG len);
LONG urndis_decap(struct NepClassEth *ncp, const UBYTE *buf, const LONG datalen, BOOL more);
void urndis_rx(struct NepClassEth *ncp, UBYTE *buf, LONG len);

/* --- dev.c: SANA-II device --- */
struct NepEthDevBase * devCreate(struct NepEthBase *nh);

#endif /* RNDIS_CLASS_H */
