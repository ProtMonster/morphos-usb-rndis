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
 * debug.h - debug output macros.
 *
 * Build with "make DEBUG=1" to get kprintf() output in the MorphOS debug
 * output (serial port or the RAM debug buffer, depending on boot options).
 * In normal builds every KPRINTF()/DBG() compiles to nothing, so there is no
 * speed or size cost.
 *
 * Usage:
 *   KPRINTF(level, ("format %ld\n", value));   <- note the double brackets
 *   Only messages with level >= DB_LEVEL are printed.
 *
 * Important events that the user should see even without a debug build are
 * reported with psdAddErrorMsg() instead; those show up in Trident's
 * (Poseidon prefs) log window.
 */

#ifndef RNDIS_DEBUG_H
#define RNDIS_DEBUG_H

#define DB_LEVEL 1

#ifdef DEBUG
#if DEBUG == 0
#undef DEBUG
#endif
#endif

#ifdef DEBUG
#include <clib/debug_protos.h>

#define KPRINTF(l, x) do { if ((l) >= DB_LEVEL) \
     { kprintf("rndis:%s/%lu: ", __func__, (unsigned long) __LINE__); kprintf x; } } while (0)
#define DB(x) x
void dumpmem(void *mem, unsigned long int len);

#else /* !DEBUG */

#define KPRINTF(l, x) ((void) 0)
#define DB(x)

#endif /* DEBUG */

#endif /* RNDIS_DEBUG_H */
