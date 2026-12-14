/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_LISTBOX_H
#define MW_UI_LISTBOX_H
#include "ui/scrollbar.h"

/* ui/listbox.h -- a LIST BOX (1.1-alpha-14): a white field of equal-height rows, one selected, with the standard scroll bar (ui/scrollbar.h) on the right
 * when there are more rows than fit. The owner keeps an lbx_t and supplies the rows' CONTENT through a callback, so the same box serves a list of
 * pointers (apps/setting_mouse.h) or anything else:
 *
 *     lbx_t b = { x, y, w, h, row_h, count };            (set x, y, w, h and count each frame; top and sel persist)
 *     lbx_draw(&b, draw_row);                            draw_row(index, x, y, w, h, selected) paints one row inside the clip
 *     lbx_click(&b, mx, my)  -> 1 when the click was in the box (it selects a row, or presses the scroll bar: arrows, track, thumb)
 *     lbx_key(&b, KEY_UP / KEY_DOWN) -> 1 when the selection moved (and the list scrolled to show it)
 *     lbx_wheel(&b, notches) -> 1 when the list scrolled
 *     lbx_detach(&b)         when the page that owns the box goes away (the scroll bar then has nothing to scroll)
 * The bar is the standard one (ui/scrollbar.h), registered under SB_OWNER_LISTBOX for whichever box was drawn or clicked last (lbx_cur, as the
 * drop-down does with dd_cur): so the arrows, the page jumps, DRAGGING THE THUMB (the input loop already polls sb_drag) and the wheel all work.
 * Scrolling does not move the selection, and drawing does not pull the selection back into view -- only the keyboard does.
 * Needs ui/scrollbar.h, ui/widgets.h and the clip functions of vga.h. */

#define SB_OWNER_LISTBOX 24           /* ui/scrollbar.h owner ids: windows use 0..WIN_ID_COUNT-1 (below 24), 24 is this, 25 the drop-downs, 26..29 the folder trees of MiniFiles, 32+ the horizontal bars */

typedef struct { int x, y, w, h, row_h, count; int top, sel; } lbx_t;
typedef void (*lbx_row_fn)(int index, int x, int y, int w, int h, int selected);

static inline int lbx_rows(const lbx_t *b) { int r = (b->h - 2) / b->row_h; return r < 1 ? 1 : r; }
static inline int lbx_has_bar(const lbx_t *b) { return b->count > lbx_rows(b); }
static inline int lbx_inner_w(const lbx_t *b) { return b->w - 2 - (lbx_has_bar(b) ? SB_W + 1 : 0); }

void lbx_detach(lbx_t *b);

void lbx_draw(lbx_t *b, lbx_row_fn row);
int lbx_click(lbx_t *b, int mx, int my);
int lbx_key(lbx_t *b, int k);
/* The wheel: notches > 0 scroll down. 1 = the list scrolled (it had something to scroll). */
int lbx_wheel(lbx_t *b, int notches);

#endif
