/*
 * Copyright (c) 2026 ProtMonster (Bertold Mayer)
 * Licence: MIT (see LICENSE). Provided "as is", without warranty of any kind.
 */

/*
 * compat.h - small helpers that replace AROS-only macros on MorphOS.
 *
 * The original driver comes from AROS. AROS has its own macros for
 * byte-order conversion (AROS_LONG2LE, AROS_BE2WORD, ...). MorphOS does not,
 * so we define simple equivalents here.
 *
 * Byte order primer:
 *   - PowerPC (MorphOS) is BIG-endian: the most significant byte comes first.
 *   - RNDIS messages are LITTLE-endian (Microsoft/Intel heritage).
 *   - Ethernet headers ("network byte order") are BIG-endian, so on PowerPC
 *     they need NO conversion at all.
 */

#ifndef RNDIS_COMPAT_H
#define RNDIS_COMPAT_H

#include <stdint.h>

/* Host (big-endian) <-> little-endian 32-bit conversion. A byte swap works in
 * both directions, so htole32 and letoh32 are the same operation. */
#define htole32(x) ((uint32_t) __builtin_bswap32((uint32_t) (x)))
#define letoh32(x) ((uint32_t) __builtin_bswap32((uint32_t) (x)))

/* Big-endian (network order) <-> host: a no-op on PowerPC. */
#define BE2WORD(x) ((UWORD) (x))

/* exec.library list initialisation, as spelled by AROS code. */
#ifndef NewList
#define NewList(l) NEWLIST(l)
#endif

#define min(x,y) (((x) < (y)) ? (x) : (y))
#define max(x,y) (((x) > (y)) ? (x) : (y))

#endif /* RNDIS_COMPAT_H */
