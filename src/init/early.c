/* SPDX-License-Identifier: GPL-3.0-only */
#include "init/early.h"
#include "kernel/types.h"
#include "arch/i386/mm/memmap.h"

/* The buffers evicted from .bss (memmap.h: MW_BSSX_BASE..MW_BSSX_END) used to be born zeroed, and some of them keep state, so they
 * are cleared HERE, before the boot (init/init.c) touches anything. No module may rely on their contents earlier than this. */
void mw_early_init(void) {
    for (volatile u32 *z = (volatile u32 *)MW_BSSX_BASE; z < (volatile u32 *)MW_BSSX_END; z++) *z = 0;
}
