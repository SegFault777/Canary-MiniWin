/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_WIDGETS_H
#define MW_UI_WIDGETS_H
#include "drivers/console/vga.h"
#include "kernel/types.h"

/* ui/widgets.h -- every reusable piece of chrome, drawn from theme roles (ui/theme.h).
 *
 * These were previously copy-pasted per window (the three title-bar buttons alone existed in four copies).
 * Each function here reproduces the exact pixels the copies drew, so the refactor changed nothing on screen
 * (tools/test/ui_golden.sh proves it). Rules of the house:
 *   - widgets only DRAW. They keep no state and make no decisions; hover/pressed/focus arrive as arguments.
 *   - geometry (where is the button?) stays with the window that owns it; widgets take plain rectangles.
 *   - a widget that picks a text color for you returns it (ui_item, ui_button), so the caller never has to
 *     remember which text color goes on which fill.
 * Requires: vga.h (bb_*), font.h, theme.h.
 */

/* ---- lines ---- */
static inline void ui_hline(int x, int y, int w, u32 c) { for (int i = 0; i < w; i++) bb_putpixel(x + i, y, c); }
static inline void ui_vline(int x, int y, int h, u32 c) { for (int j = 0; j < h; j++) bb_putpixel(x, y + j, c); }

/* ---- surfaces ---- */
/* A raised (or, while pressed, sunken) 3D button face: light top-left / dark bottom-right, flipped while pressed.
 * The interior is left clean for a label or glyph (callers nudge it +1,+1 while pressed so it looks like it sank). */
void ui_bevel(int x, int y, int w, int h, int pressed);

/* A framed panel: optional drop shadow (offset `shadow`, 0 = none), TH_FACE body, TH_OUTLINE frame.
 * Menus, dialogs, popups and windows are all this. */
void ui_panel(int x, int y, int w, int h, int shadow);

/* A whole window frame: shadow (not when maximized -- it would hang off the screen edge), body, outline, title bar. */
void ui_window_frame(int x, int y, int w, int h, int maximized, const char *title);
void ui_window_frame_ic(int x, int y, int w, int h, int maximized, const char *title, int icon);

/* A sunken, typeable field: `fill` background, a 1px frame that is TH_SHADOW (or TH_ACCENT when focused) on the
 * top/left and TH_FACE on the bottom/right. (Used where the frame sits INSIDE the rectangle.) */
void ui_field(int x, int y, int w, int h, u32 fill, int focused);

/* A "well": the rectangle is filled, and a TH_SHADOW outline is drawn just OUTSIDE it (Notepad's edit area). */
void ui_well(int x, int y, int w, int h, u32 fill);

/* The little inset readout (the taskbar clock): a 1px frame, dark top/left when idle, flipped while `active`. */
void ui_readout(int x, int y, int w, int h, int active);

/* ---- selectable things ---- */
/* A row in a menu / list / sidebar: accent fill with inverse text when `selected` (hovered or current),
 * face fill with normal text otherwise. Returns the text color to draw the label with. */
u32 ui_item(int x, int y, int w, int h, int selected);

/* A flat outlined button (the confirm dialog's Yes/No): field-colored, accent on hover. Returns the label color. */
u32 ui_button_flat(int x, int y, int w, int h, int hover);

/* A labelled bevel button; the label sinks by one pixel while pressed. */
void ui_button(int x, int y, int w, int h, const char *label, int label_dx, int label_dy, int pressed);

/* The standard _ [] X trio, laid out by the caller's geometry. */
void ui_titlebar_buttons(int min_x, int max_x, int close_x, int y, int p_min, int p_max, int p_close);

/* ---- scrollbar: a track with a proportional thumb (the caller computes the thumb's place) ---- */
void ui_scrollbar(int x, int y, int w, int h, int thumb_y, int thumb_h);

#endif
