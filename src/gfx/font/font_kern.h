/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_FONT_KERN_H
#define MW_FONT_KERN_H
#include "kernel/types.h"

/* font_kern.h -- the kerning arithmetic of font.h (see the long comment there), on an EXPLICIT glyph and cell size instead of the font face
 * that happens to be selected. font.h's font_adv()/font_kern() call these with the current face and FONT_CELL; the HTML engine (layout.h,
 * render.h) calls them with the built-in 11-pixel table it always paints from, so a page is measured with the very glyphs it is painted
 * with, and so that a host test can build the engine without the screen code of font.h. Only needs the u16 type. */

#define KERN_MAX 2

static inline int fk_first(u16 b) { return b ? __builtin_clz((u32)b << 16) : 99; }     /* column (0 = leftmost) of the first pixel in a row */
static inline int fk_last(u16 b)  { return b ? 15 - __builtin_ctz((u32)b) : -99; }     /* column of the last pixel in a row */
int fkx_ink_l(const u16 *g, int cell);
int fkx_ink_r(const u16 *g, int cell);
/* A glyph only one or two columns wide (. , : ; i l) gets one extra empty column on EACH side: without it a full stop sits right
 * up against the curve of the letter before it and reads as part of that letter ("SETTING.MWP" looked like "SETTINGMWP"). */
int fkx_pad(const u16 *g, int cell);
/* how far to the right the NEXT character starts after glyph g (kerned); g == 0: a character the font does not have */
int fkx_adv(const u16 *g, char c, int cell);
/* the extra shift (0 .. -KERN_MAX) between glyph ga and a following glyph gb */
int fkx_kern(const u16 *ga, const u16 *gb, int cell);

#endif
