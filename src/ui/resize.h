/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_RESIZE_H
#define MW_UI_RESIZE_H

/* ui/resize.h -- window edge/corner resize hit-testing.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * Window edge/corner resizing
 *
 * A thin margin straddling each window's border acts as a grab zone --
 * hovering it swaps the cursor to the matching directional arrow, and
 * pressing there starts a resize instead of a drag or a content click.
 * Corners resize two edges at once; maximized windows aren't resizable
 * at all (same as real window managers -- there's nothing to resize
 * when a window is already filling all the space it can).
 * ============================================================ */
#define RESIZE_MARGIN 4

#define RESIZE_NONE 0
#define RESIZE_N    1
#define RESIZE_S    2
#define RESIZE_E    4
#define RESIZE_W    8

/* Walks z-order front-to-back (same priority as click hit-testing) and
 * returns the resize zone under (px,py) for whichever window is
 * topmost there, plus that window's id via *out_win_id. A maximized
 * window still "claims" the point (so clicks there don't fall through
 * to whatever's behind it) but always reports RESIZE_NONE, since it
 * can't be resized while maximized. */
int compute_hover_resize_zone(int px, int py, int *out_win_id);

/* Active resize, if any -- one shared mechanism for every window, same
 * pattern as dragging_id. */
extern int resizing_id;
extern int resizing_zone;
extern int resize_start_mx;
extern int resize_start_my;
extern int resize_start_x;
extern int resize_start_y;
extern int resize_start_w;
extern int resize_start_h;

#endif
