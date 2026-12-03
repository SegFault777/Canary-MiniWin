/* SPDX-License-Identifier: GPL-3.0-only */
/* resize.c -- the definitions of ui/resize.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/resize.h"
#include "apps/notepad/windows.h"
#include "lib/string/util.h"
#include "ui/window.h"

/* Which edges (if any) of THIS window's rect are under (px,py), given
 * the window's own current geometry -- corners come back as two bits
 * set together (e.g. RESIZE_N|RESIZE_W for the top-left corner). */
static int resize_zone_at(int px, int py, int x, int y, int w, int h) {
    int within_x = (px >= x - RESIZE_MARGIN && px <= x + w + RESIZE_MARGIN);
    int within_y = (py >= y - RESIZE_MARGIN && py <= y + h + RESIZE_MARGIN);
    int on_top    = within_x && py >= y - RESIZE_MARGIN     && py <= y + RESIZE_MARGIN;
    int on_bottom = within_x && py >= y + h - RESIZE_MARGIN && py <= y + h + RESIZE_MARGIN;
    int on_left   = within_y && px >= x - RESIZE_MARGIN     && px <= x + RESIZE_MARGIN;
    int on_right  = within_y && px >= x + w - RESIZE_MARGIN && px <= x + w + RESIZE_MARGIN;

    int zone = RESIZE_NONE;
    if (on_top) zone |= RESIZE_N;
    if (on_bottom) zone |= RESIZE_S;
    if (on_left) zone |= RESIZE_W;
    if (on_right) zone |= RESIZE_E;
    return zone;
}

/* Walks z-order front-to-back (same priority as click hit-testing) and
 * returns the resize zone under (px,py) for whichever window is
 * topmost there, plus that window's id via *out_win_id. A maximized
 * window still "claims" the point (so clicks there don't fall through
 * to whatever's behind it) but always reports RESIZE_NONE, since it
 * can't be resized while maximized. */
int compute_hover_resize_zone(int px, int py, int *out_win_id) {
    for (int zi = z_count - 1; zi >= 0; zi--) {
        int id = z_order[zi];
        if (!win_is_open(id) || win_is_minimized(id)) continue;
        window_t *w = win_ptr(id);
        int m = DLG_IS(id) ? 0 : RESIZE_MARGIN;          /* a dialog has a fixed size: no grab margin around it, nothing to resize */
        int ex = w->x - m, ey = w->y - m;
        int ew = w->w + 2 * m, eh = w->h + 2 * m;
        if (!in_rect(px, py, ex, ey, ew, eh)) continue;
        *out_win_id = id;
        if (w->maximized || DLG_IS(id)) return RESIZE_NONE;
        return resize_zone_at(px, py, w->x, w->y, w->w, w->h);
    }
    *out_win_id = -1;
    return RESIZE_NONE;
}

/* Active resize, if any -- one shared mechanism for every window, same
 * pattern as dragging_id. */
int resizing_id = -1;

int resizing_zone = RESIZE_NONE;

int resize_start_mx;

int resize_start_my;

int resize_start_x;

int resize_start_y;

int resize_start_w;

int resize_start_h;

