/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_NOTEPAD_EDIT_H
#define MW_APPS_NOTEPAD_EDIT_H
#include "apps/notepad/windows.h"
#include "kernel/types.h"

/* apps/notepad/edit.h -- Notepad's text cursor and selection (1.1-alpha-14). Until now Notepad could only append; now there is a caret anywhere
 * in the text and a selection range, set with the mouse (click, drag, Shift+click), the keyboard (arrows, Home, End, with Shift to extend) or
 * Edit > Select All. All positions are BYTE indexes that sit on character boundaries (a Hangul syllable is 3 bytes).
 *
 * The layout rules (a kerned advance per character -- np_adv() in save.h, FONT_CELL for Hangul -- wrap when a row is full, '\n' ends a row) are the ones np_rows_ex() in save.h and the
 * drawing code in draw.h use; np_pos_of() and np_idx_at() are the same walk, answering "where is byte i" and "which byte is at (row, x)".
 *
 * Typing keeps the old way of working -- the Hangul IME and every editing helper append at the END of the text -- and np_rotate_new() then
 * moves what was appended to the caret (three reversals, no extra buffer). Needs save.h (edit_x(), np_wrap_limit(), np_visible_rows()). */

#define NPB(n) ((n)->text_buf)
static inline u32 np_sel_lo(void) { return active_np->caret < active_np->anchor ? active_np->caret : active_np->anchor; }
static inline u32 np_sel_hi(void) { return active_np->caret < active_np->anchor ? active_np->anchor : active_np->caret; }
static inline int np_has_sel(void) { return active_np->caret != active_np->anchor; }
void np_clamp(void);
u32 np_char_back(u32 i);
u32 np_char_fwd(u32 i);

/* Where byte index idx is drawn: its row and its x offset inside the row (a wrapped character is at the start of the next row). */
void np_pos_of(u32 idx, int *prow, int *prel);
/* The byte index nearest to x (pixels from the row's left edge) on row row_t; past the end of a row it is the row's end, past the last row the end of the text. */
u32 np_idx_at(int row_t, int x);

void np_del_range(u32 a, u32 b);

/* Whatever was appended at the end since the text was `before` bytes long moves to the caret, and the caret moves behind it. */
void np_rotate_new(u32 before);
/* Inserts n bytes at the caret (as many as fit). Returns how many went in. */
u32 np_insert(const char *s, u32 n);
void np_commit_ime(void);

/* ---- the mouse ---- */
int np_edit_hit(int px, int py);

void np_mouse_down(int px, int py, int shift);
void np_mouse_drag(int px, int py);

#endif
