/* SPDX-License-Identifier: GPL-3.0-only */
/* clipboard.c -- the definitions of ui/clipboard.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/clipboard.h"
#include "arch/i386/mm/memmap.h"
#include "kernel/types.h"

u32  clip_len = 0;

int clip_set(const void *data, u32 len) {
    if (len > CLIP_MAX || (len && !data)) return 0;
    for (u32 i = 0; i < len; i++) clip_buf[i] = ((const char *)data)[i];
    clip_len = len;
    return 1;
}

/* Copies up to max bytes into dst; returns the clipboard's full length (so a caller can tell it was cut short). */
u32 clip_get(void *dst, u32 max) {
    u32 n = clip_len < max ? clip_len : max;
    for (u32 i = 0; i < n; i++) ((char *)dst)[i] = clip_buf[i];
    return clip_len;
}

