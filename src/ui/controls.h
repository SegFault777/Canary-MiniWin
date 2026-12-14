/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_CONTROLS_H
#define MW_UI_CONTROLS_H
#include "kernel/types.h"

/* ui/controls.h -- reusable dialog controls (1.1-alpha-14): the DROP-DOWN LIST (combo box), the CHECK BOX, and the small things every property sheet is made of:
 * ui_group (a titled group box), ui_pushbutton (a push button that can be pressed or disabled), ui_radio, ui_slider (a trackbar with tick marks) +
 * ui_slider_pos (the value under the pointer), ui_label (a text that can be greyed out, embossed like Windows' disabled text) and ui_sunken (a sunken panel).
 * The Date/Time and Mouse sheets (apps/setting_dt.h, apps/setting_mouse.h) are built from these and from ui/sheet.h; nothing here is specific to them.
 *
 * A drop-down is a dd_t: the closed box (a sunken field with the chosen entry and an arrow button) and, while it is open, a list under it.
 * The list's scroll bar is NOT drawn here: it is the same bar every window uses (ui/scrollbar.h -- sb_draw_at, sb_press, sb_drag, sb_wheel), registered
 * under SB_OWNER_DROPDOWN, so it looks and behaves exactly like the others (arrows, page jumps, a draggable thumb, the wheel). Only one list
 * is open at a time; dd_cur names it for the scroll bar's callbacks.
 *
 * Use: keep a dd_t; every frame dd_place() it (x, y, w) and dd_draw() it -- and dd_draw_list() LAST, so the open list covers what is under it;
 * dd_click() on a left press, dd_wheel() on the wheel. dd_click() returns 1 when it used the click and sets d->changed when the choice changed. */

#define SB_OWNER_DROPDOWN 25          /* ui/scrollbar.h owner ids: windows use 0..WIN_ID_COUNT-1, 24 is the list box, 26..29 are MiniFiles' trees, 32+ are the horizontal bars */
#define DD_ROW   14                   /* the height of one row of the list */
#define DD_BOX_H 18                   /* the height of the closed box */

typedef struct {
    int x, y, w;                      /* the closed box: left, top, width (height is DD_BOX_H) */
    int n, sel, top, rows;            /* entries, the chosen one, the first visible one, rows to show when open */
    const char *(*text)(int i);       /* the label of entry i */
    int open, changed;
} dd_t;

static inline int dd_rows_shown(const dd_t *d) { return d->n < d->rows ? d->n : d->rows; }
static inline int dd_list_h(const dd_t *d) { return dd_rows_shown(d) * DD_ROW + 2; }
static inline int dd_has_bar(const dd_t *d) { return d->n > d->rows; }

void dd_init(dd_t *d, int n, const char *(*text)(int), int rows);
void dd_place(dd_t *d, int x, int y, int w);
void dd_close(dd_t *d);

/* The closed box. */
void dd_draw(const dd_t *d);
/* The open list (draw it after everything it covers). */
void dd_draw_list(const dd_t *d);

/* A left press. 1 = used (opened or closed the list, picked an entry, or pressed the scroll bar); d->changed is set when the choice changed. */
int dd_click(dd_t *d, int px, int py);
/* The wheel while the list is open scrolls it; 1 = used. */
int dd_wheel(dd_t *d, int notches);

/* ---- a plain line (Bresenham) and the check box ---- */
void ui_line(int x0, int y0, int x1, int y1, u32 c);
/* A 13x13 check box at (x, y). */
void ui_checkbox(int x, int y, int on);

/* ---------------------------------------------------------------- the small widgets of a property sheet */
/* A text that may be disabled: greyed, with the light "emboss" shadow one pixel down and right, as Windows draws it. */
void ui_label(int x, int y, const char *s, int enabled);
/* A group box: an etched frame with its title sitting in a gap of the top edge. (x, y, w, h) is the frame. */
void ui_group(int x, int y, int w, int h, const char *label);
/* A push button. Held down (pressed): the bevel sinks and the label moves one pixel. Disabled: the label is greyed and it never looks pressed. */
void ui_pushbutton(int x, int y, int w, int h, const char *label, int pressed, int enabled);
/* A sunken panel filled with the dialog colour (the preview box of a pointer, a test area). */
void ui_sunken(int x, int y, int w, int h);
/* A check box with its label to the right (the box is ui_checkbox() above). */
void ui_checkbox_label(int x, int y, const char *label, int checked, int enabled);
/* A radio button, 12 x 12 at (x, y): a sunken round field, a dot when on. Round: the distance from the centre in half pixels picks the ring. */
void ui_radio(int x, int y, int on);
/* A trackbar: the groove, tick marks under it for the values 0 .. max, and the thumb. It is 26 pixels high (hit-test (x, y - 2, w, 28)). */
#define UI_SLIDER_H 26
void ui_slider(int x, int y, int w, int pos, int max, int enabled);
/* The value 0 .. max the pointer at mx means on a slider drawn at (x, w). */
int ui_slider_pos(int x, int w, int max, int mx);

#endif
