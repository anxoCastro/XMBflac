/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - cache flush after patching code.
 *
 * Replaces ARK-4's sctrlFlushCache(), which PRO CFW does not export. The two
 * kernel calls below exist on every custom firmware.
 */
#ifndef XMBFLAC_CACHE_H
#define XMBFLAC_CACHE_H

#include <psputils.h>

/* Make freshly written code visible to instruction fetch: write the data
 * cache back first, then drop the instruction cache. */
static inline void flush_code_cache(void)
{
    sceKernelDcacheWritebackInvalidateAll();
    sceKernelIcacheInvalidateAll();
}

#endif /* XMBFLAC_CACHE_H */
