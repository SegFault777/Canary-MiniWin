/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_MWP_META_H
#define MW_MWP_META_H
#include "fs/mwfs/fs.h"
#include "kernel/types.h"

/* mwp_meta.h -- what the kernel knows about an installed program beyond its name: the icon and title packed into its file (see
 * mwp_trailer_t in mwp.h and tools/mwp_pack.py). Read lazily, the first time a program's icon is wanted (desktop, title bar, task bar,
 * MiniFiles), converted to the 0xAARRGGBB the drawing code uses, kept in heap blocks (mm.h), and dropped when the slot's file changes or
 * goes away. A program without a trailer simply has no meta: callers fall back to the generic program icon and the file name.
 * Needs: fs.h (prog_tab, prog_load_slot), mm.h, mwp.h. Not re-entrant, like everything else here. */

typedef struct { u32 ino, len; u8 state; u32 *i16, *i32; char title[24]; } mwp_meta_t;
extern mwp_meta_t mwp_meta[PROG_MAX_SLOTS];

/* Makes sure slot's meta is current. */
void mwp_meta_ensure(int slot);
const u32 *mwp_icon16_of(int slot);
const u32 *mwp_icon32_of(int slot);

#endif
