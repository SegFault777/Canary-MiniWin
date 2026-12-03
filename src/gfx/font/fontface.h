/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_FONTFACE_H
#define MW_FONTFACE_H
#include "gfx/font/fontpack.h"
#include "gfx/font/fonttf.h"
#include "kernel/types.h"

/* fontface.h -- changing the system font FACE at run time (1.1-alpha-14).
 *
 * A face is a cell size plus a Latin table and a Hangul table (src/gfx/font/font.h). The font pack (src/gfx/font/fontpack.h) carries Galmuri 7, 9, 11, 14 and
 * 11 Bold; face 0 -- the built-in Galmuri11 -- lives in kernel memory. fontface_use() loads another face into a heap block and points font.h's
 * variables at it: everything that draws or measures text goes through FONT_CELL, font_desc and the table pointers, so the whole desktop follows.
 * (The HTML engine draws from the built-in tables on purpose, scaled to the page's own font size.)
 *
 * A second, temporary face can be loaded just to be LOOKED AT (the preview in the Fonts folder): fontface_preview_enter() swaps the variables to it,
 * the caller draws, fontface_preview_leave() puts them back.
 * Needs fontpack.h (fp_ent, fp_n, fp_load), font.h, font_ko.h, mm.h. */

extern int fontface_pref;
extern int fontface_cur;

extern int fontface_order[FP_MAX + UFT_MAX];
extern int fontface_count;

/* A face index: 0 .. fp_n-1 is a pack face, fp_n .. fp_n+uft_n-1 an installed TrueType font (fonttf.h). */
int fontface_is_ttf(int idx);
int fontface_cell(int idx);
/* 1 = this face is the one on screen, at the size it is listed with (a TrueType font whose size was changed since needs building again) */
int fontface_in_use(int idx);

void fontface_init_order(void);
/* "Galmuri11", "Galmuri11 Bold" ... */
void fontface_name(int idx, char *out, u32 cap);
int fontface_find(int cell, int bold);

typedef struct { int cell, desc; const u16 *latin, *ko, *jamo; } fontface_tables_t;

/* Makes pack face `idx` the system font. 1 = done (or already in use), 0 = it could not be loaded (the old face stays). */
int fontface_use(int idx);

void fontface_pv_free(void);
int fontface_pv_load(int idx);
/* Swap the drawing variables to the previewed face; the caller draws, then calls _leave with the same saved state. */
int fontface_pv_enter(fontface_tables_t *saved);
void fontface_pv_leave(const fontface_tables_t *saved);

#endif
