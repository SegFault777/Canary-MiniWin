/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_SHEET_H
#define MW_UI_SHEET_H
#include "kernel/types.h"

/* ui/sheet.h -- the frame of a PROPERTY SHEET (1.1-alpha-14): a row of tabs, the page under them, and the OK / Cancel / Apply row at the bottom, laid out
 * inside a window's client area the same way for every sheet of the Control Panel (Date/Time, Mouse ...). A sheet keeps its own state and draws what is
 * INSIDE the page; this file does the part they all share:
 *
 *     sheet_t g; sheet_geo(&g, win_x, body_y, win_w, status_y, MIN_W, MIN_PAGE_H);   -- the rectangles; g.ok = 0 when the window is too small
 *     sheet_draw_frame(&g, label_fn, n_tabs, active);                                 -- the page border and the tabs (the active one raised)
 *     sheet_tab_at(&g, label_fn, n_tabs, mx, my)                                      -- the tab under a click, or -1
 *     sheet_footer_draw(&g, pressed, apply_enabled) / sheet_footer_hit(&g, mx, my, apply_enabled)   -- OK (1), Cancel (2), Apply (3)
 *     sheet_hint_draw / sheet_hint_hit                                                -- what is shown instead when the window is too small
 *
 * Buttons fire on RELEASE over the button that was pressed (the sheet remembers which in its own variable and calls sheet_footer_hit() again).
 * Also here: sheet_icon32(), the 32 x 32 icons of the icon catalog looked up BY NAME (and the question mark when the pack lacks one), cached.
 * Needs ui/controls.h (ui_pushbutton) and the icon catalog (ui/icons.h). */

typedef struct { int X, Y, W, H; int px, py, pwid, ph; int ok; } sheet_t;
typedef const char *(*sheet_label_fn)(int i);

void sheet_geo(sheet_t *g, int win_x, int body_y, int win_w, int status_y, int min_w, int min_page_h);

/* The page's border, then the tabs on top of it (the active one is taller and opens the page's top edge). */
void sheet_draw_frame(const sheet_t *g, sheet_label_fn lab, int n, int active);
int sheet_tab_at(const sheet_t *g, sheet_label_fn lab, int n, int mx, int my);

/* OK / Cancel / Apply, bottom right. `pressed` = the button the mouse is held down on (1, 2, 3) or 0. */
void sheet_footer_draw(const sheet_t *g, int pressed, int apply_enabled);
int sheet_footer_hit(const sheet_t *g, int mx, int my, int apply_enabled);
/* A window too small for the sheet: a sentence and a Cancel button (so it can still be left). Cancel is button 2. */
void sheet_hint_draw(const sheet_t *g, int win_x, int body_y, int pressed);
int sheet_hint_hit(const sheet_t *g, int mx, int my);

/* ---------------------------------------------------------------- 32 x 32 icons by name */
/* The icon `name` of the icon catalog as 32 x 32 ARGB pixels (cached), or, when this disk's pack does not have it, the question mark -- so a missing icon is
 * visible and asked for, never a hole. Returns 0 only when there is no memory or no question mark either. Up to 8 different names. */
#define SHEET_ICON_CACHE 16
typedef struct { char name[20]; u32 *px; } sheet_icon_cache_s;

const u32 *sheet_icon32(const char *name);

#endif
