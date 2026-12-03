/* SPDX-License-Identifier: GPL-3.0-only */
/* scrollbar.c -- the definitions of ui/scrollbar.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/scrollbar.h"
#include "drivers/console/vga.h"
#include "lib/string/util.h"
#include "ui/theme.h"
#include "ui/widgets.h"

sb_target_t sb_targets[SB_MAX_TARGETS];

int sb_drag_owner = -1;

static int sb_drag_grab = 0;

/* the thumb inside a bar of height h: its top (absolute y) and height */
static void sb_thumb(int y, int h, int total, int page, int pos, int *ty, int *th) {
    int track = h - 2 * SB_ARROW;
    if (track < 4) track = 4;
    int t = total > 0 && total > page ? (track * page) / total : track;
    if (t < SB_MIN_THUMB) t = SB_MIN_THUMB;
    if (t > track) t = track;
    int room = track - t, max = sb_max_pos(total, page);
    *th = t;
    *ty = y + SB_ARROW + (max > 0 ? (room * pos) / max : 0);
}

static void sb_arrow(int x, int y, int up, int pressed) {
    ui_button(x, y, SB_W, SB_ARROW, "", 0, 0, pressed);
    int cx = x + SB_W / 2, cy = y + SB_ARROW / 2;
    for (int i = 0; i < 4; i++) {
        int w = up ? i : 3 - i, yy = cy - 2 + i;
        for (int k = -w; k <= w; k++) bb_putpixel(cx + k, yy, TH_TEXT);
    }
}

static void sb_arrow_h(int x, int y, int left, int pressed) {
    ui_button(x, y, SB_ARROW, SB_W, "", 0, 0, pressed);
    int cx = x + SB_ARROW / 2, cy = y + SB_W / 2;
    for (int i = 0; i < 4; i++) {
        int w = left ? i : 3 - i, xx = cx - 2 + i;
        for (int k = -w; k <= w; k++) bb_putpixel(xx, cy + k, TH_TEXT);
    }
}

void sb_draw_at(int x, int y, int h, int total, int page, int pos) {
    int ty, th;
    sb_thumb(y, h, total, page, pos, &ty, &th);
    ui_scrollbar(x, y + SB_ARROW, SB_W, h - 2 * SB_ARROW, ty, th);
    sb_arrow(x, y, 1, 0);
    sb_arrow(x, y + h - SB_ARROW, 0, 0);
}

/* the same bar lying down: x/y = its left/top, len = its width */
static void sb_draw_at_h(int x, int y, int len, int total, int page, int pos) {
    int tx, tw;
    sb_thumb(x, len, total, page, pos, &tx, &tw);
    bb_fillrect(x + SB_ARROW, y, len - 2 * SB_ARROW, SB_W, TH_SCROLL_TRACK);
    bb_fillrect(tx, y + 1, tw, SB_W - 2, TH_SCROLL_THUMB);
    sb_arrow_h(x, y, 1, 0);
    sb_arrow_h(x + len - SB_ARROW, y, 0, 0);
}

void sb_draw(int owner) {
    int x, y, h, total, page, pos;
    if (owner < 0 || owner >= SB_MAX_TARGETS || !sb_targets[owner].geom) return;
    if (!sb_targets[owner].geom(&x, &y, &h, &total, &page, &pos)) return;
    if (sb_targets[owner].horiz) sb_draw_at_h(x, y, h, total, page, pos); else sb_draw_at(x, y, h, total, page, pos);
}

/* A left-button press. 1 = the bar took it (an arrow step, a page jump, or the start of a thumb drag). */
int sb_press(int owner, int px, int py) {
    int x, y, h, total, page, pos;
    if (owner < 0 || owner >= SB_MAX_TARGETS || !sb_targets[owner].geom || !sb_targets[owner].geom(&x, &y, &h, &total, &page, &pos)) return 0;
    int hz = sb_targets[owner].horiz;
    if (hz ? !in_rect(px, py, x, y, h, SB_W) : !in_rect(px, py, x, y, SB_W, h)) return 0;
    int c = hz ? px : py, o = hz ? x : y;                       /* along-the-bar coordinate of the press, and of the bar's start */
    int line = sb_targets[owner].line;
    if (c < o + SB_ARROW)                pos -= line;
    else if (c >= o + h - SB_ARROW)      pos += line;
    else {
        int ty, th;
        sb_thumb(o, h, total, page, pos, &ty, &th);
        if (c < ty)                      pos -= page > line ? page - line : page;       /* the track before the thumb: a page back */
        else if (c >= ty + th)           pos += page > line ? page - line : page;
        else { sb_drag_owner = owner; sb_drag_grab = c - ty; return 1; }              /* on the thumb: start dragging it */
    }
    sb_targets[owner].set(sb_clamp(pos, total, page));
    return 1;
}

/* Called every poll while the button is held: moves the position with the thumb. */
void sb_drag(int px, int py) {
    if (sb_drag_owner < 0) return;
    int x, y, h, total, page, pos;
    sb_target_t *t = &sb_targets[sb_drag_owner];
    if (!t->geom || !t->geom(&x, &y, &h, &total, &page, &pos)) { sb_drag_owner = -1; return; }
    int o = t->horiz ? x : y, c = t->horiz ? px : py;
    int ty, th;
    sb_thumb(o, h, total, page, pos, &ty, &th);
    int track = h - 2 * SB_ARROW, room = track - th, max = sb_max_pos(total, page);
    int want = c - sb_drag_grab - (o + SB_ARROW);
    if (want < 0) want = 0;
    if (want > room) want = room;
    t->set(room > 0 ? (want * max) / room : 0);
}

/* The wheel over a window: notches > 0 scroll DOWN (towards the end of the content). */
int sb_wheel(int owner, int notches) {
    int x, y, h, total, page, pos;
    if (owner < 0 || owner >= SB_MAX_TARGETS || !sb_targets[owner].geom || !sb_targets[owner].geom(&x, &y, &h, &total, &page, &pos)) return 0;
    sb_targets[owner].set(sb_clamp(pos + notches * SB_WHEEL_LINES * sb_targets[owner].line, total, page));
    return 1;
}

