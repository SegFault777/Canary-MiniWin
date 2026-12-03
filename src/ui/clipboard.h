/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_CLIPBOARD_H
#define MW_CLIPBOARD_H
#include "kernel/types.h"

/* clipboard.h -- the one clipboard of the OS (1.1-alpha-11): plain bytes, at most CLIP_MAX. Notepad's Edit menu cuts, copies and
 * pastes through it, and programs reach it with sys.clipboard_get / clipboard_set (sdk/include/mwp_abi.h, ABI 3), so text copied in a
 * program can be pasted into Notepad and the other way round. Text only; a copy that is longer than CLIP_MAX is refused, not cut
 * (a silently shortened paste is worse than none). */
#define CLIP_MAX 4096u
#define clip_buf ((char *)MW_BSSX_CLIP)     /* lives in memmap.h's evicted-from-.bss block; kernel.c zeroes it at boot */
extern u32  clip_len;

int clip_set(const void *data, u32 len);
/* Copies up to max bytes into dst; returns the clipboard's full length (so a caller can tell it was cut short). */
u32 clip_get(void *dst, u32 max);

#endif
