/* SPDX-License-Identifier: GPL-3.0-only */
/* util.c -- the definitions of lib/string/util.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "lib/string/util.h"
#include "kernel/types.h"

/* ---------- tiny freestanding helpers (no libc available) ---------- */
void kstrcpy_append(char *buf, u32 *len, u32 maxlen, char c) {
    if (*len < maxlen - 1) {
        buf[*len] = c;
        (*len)++;
        buf[*len] = 0;
    }
}

/* Plain "copy src into dst, truncating at dst_sz - 1, always
 * NUL-terminated" -- the freestanding equivalent of strlcpy(), which
 * this kernel doesn't have because it has no libc at all. Used wherever
 * a fixed-size buffer needs to hold a whole string at once rather than
 * being built up character-by-character via kstrcpy_append() (which
 * wants a running length counter the caller has to keep alive; this
 * doesn't). */
void kstrcpy(char *dst, const char *src, u32 dst_sz) {
    u32 i = 0;
    while (src[i] && i < dst_sz - 1) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

/* simple busy-wait delay, calibrated roughly for typical QEMU/CPU speed */
void delay(volatile u32 loops) {
    while (loops--) { __asm__ volatile ("nop"); }
}

