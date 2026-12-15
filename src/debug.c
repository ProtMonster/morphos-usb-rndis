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
 * debug.c - hex dump helper, only compiled into DEBUG builds.
 */

#include "debug.h"

#ifdef DEBUG

/* Print a classic 16-bytes-per-line hex + ASCII dump of a memory area. */
void dumpmem(void *mem, unsigned long int len)
{
    unsigned char *p;

    if (!mem || !len) { return; }

    p = (unsigned char *) mem;

    kprintf("\n");

    do
    {
        unsigned char b, c, str[17];

        for (b = 0; b < 16; b++)
        {
            c = *p++;
            str[b] = ((c >= ' ') && (c <= 'z')) ? c : '.';
            str[b + 1] = 0;
            kprintf("%02lx ", (unsigned long) c);
            if (--len == 0) break;
        }

        while (++b < 16)
        {
            kprintf("   ");
        }

        kprintf("  %s\n", str);
    } while (len);

    kprintf("\n");
}

#endif /* DEBUG */
