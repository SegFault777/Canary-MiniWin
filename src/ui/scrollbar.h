/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_SCROLLBAR_H
#define MW_UI_SCROLLBAR_H

/* ui/scrollbar.h -- the scroll bar widget: arrow buttons, a track, a proportional thumb you can DRAG, page-up/page-down by
 * clicking the track, and the mouse wheel. One implementation for every window that scrolls (MiniWeb, MiniShell, Notepad,
 * MiniFiles), instead of four slightly different ones.
 *
 * A scroll bar is a view onto a number line: `total` units of content, `page` of them visible, `pos` the first visible
 * one (0 .. total - page). Units are whatever the app scrolls by: pixels for the browser, rows for the shell. An app
 * does not call the drawing and hit-testing functions below; it REGISTERS a target -- two small callbacks, one that
 * reports the bar's geometry and position, one that stores a new position -- and the desktop code does the rest:
 *     sb_register(WIN_ID_WEB, web_sb_geom, web_sb_set, SB_LINE_WEB);
 *     ... draw:   sb_draw(WIN_ID_WEB);
 *     ... input:  sb_press / sb_drag / sb_release / sb_wheel (ui/input.h calls them for every window)
 * HORIZONTAL BARS (1.1-alpha-12). Content wider than its window used to just run past the frame; now the same widget lies down:
 * register it with sb_register_h() under the owner id SB_H_BASE + window id. For a horizontal bar the geometry callback
 * reports the bar's LEFT x, TOP y and its LENGTH (in the `h` slot: the bar's extent along its own axis), and the model is in
 * whatever the app scrolls by horizontally (character columns for the shell, pixels for MiniFiles). Everything else -- arrows,
 * thumb, dragging, page jumps -- is the very same code as the vertical bar, working on x instead of y.
 *
 * The thumb never gets smaller than SB_MIN_THUMB, and the arithmetic stays inside 32 bits (no 64-bit division in this
 * kernel): track*page and (track-thumb)*pos are both far below 2^31 for any window that fits the screen. */

#define SB_W          12
#define SB_ARROW      12
#define SB_MIN_THUMB  10
#define SB_WHEEL_LINES 3                       /* lines per wheel notch */

/* Fills the geometry (the bar's left x, top y, height) and the model; returns 0 if the bar is not shown right now. */
typedef int  (*sb_geom_fn)(int *x, int *y, int *h, int *total, int *page, int *pos);
typedef void (*sb_set_fn)(int pos);

typedef struct { sb_geom_fn geom; sb_set_fn set; int line; int horiz; } sb_target_t;
#define SB_MAX_TARGETS 32
#define SB_H_BASE      16                      /* horizontal bars: owner = SB_H_BASE + window id (vertical owners stay below it) */
extern sb_target_t sb_targets[SB_MAX_TARGETS];
extern int sb_drag_owner;

static inline void sb_register(int owner, sb_geom_fn geom, sb_set_fn set, int line) {
    if (owner < 0 || owner >= SB_MAX_TARGETS) return;
    sb_targets[owner].geom = geom; sb_targets[owner].set = set; sb_targets[owner].line = line > 0 ? line : 1; sb_targets[owner].horiz = 0;
}
static inline void sb_register_h(int win_id, sb_geom_fn geom, sb_set_fn set, int line) {
    int owner = SB_H_BASE + win_id;
    if (win_id < 0 || owner >= SB_MAX_TARGETS) return;
    sb_targets[owner].geom = geom; sb_targets[owner].set = set; sb_targets[owner].line = line > 0 ? line : 1; sb_targets[owner].horiz = 1;
}

static inline int sb_max_pos(int total, int page) { return total > page ? total - page : 0; }
static inline int sb_clamp(int pos, int total, int page) { int m = sb_max_pos(total, page); return pos < 0 ? 0 : pos > m ? m : pos; }

void sb_draw_at(int x, int y, int h, int total, int page, int pos);

void sb_draw(int owner);
static inline void sb_draw_h(int win_id) { sb_draw(SB_H_BASE + win_id); }

/* A left-button press. 1 = the bar took it (an arrow step, a page jump, or the start of a thumb drag). */
int sb_press(int owner, int px, int py);
/* Called every poll while the button is held: moves the position with the thumb. */
void sb_drag(int px, int py);
static inline void sb_release(void) { sb_drag_owner = -1; }
static inline int sb_dragging(void) { return sb_drag_owner >= 0; }

/* The wheel over a window: notches > 0 scroll DOWN (towards the end of the content). */
int sb_wheel(int owner, int notches);
#endif
