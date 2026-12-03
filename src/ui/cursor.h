/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_CURSOR_H
#define MW_UI_CURSOR_H
#include "kernel/types.h"

/* ui/cursor.h -- the mouse pointer: thirteen shapes and the drawing of whichever one cursor_pick() chooses.
 *
 * The shapes are the icon pack's own cursors (third_party/icon-bundle/Images/Cursor/, CC BY-SA 4.0), turned into cursor_data.h by
 * tools/gen_cursors.py: a black outline around a white fill, so the pointer shows on any background. Each is an array of row-strings
 * with a hot spot (the pixel that sits on the pointer's position). Which shape to show -- resize arrows on a window's edge, an I-beam
 * over text, a hand over a link, an hourglass while the browser is loading, the four-way arrow while a window is dragged, a "no" over a
 * greyed-out menu entry, whatever a program asked for inside its own window -- is decided by cursor_pick() in ui/cursor_ctx.h, which
 * needs every window's geometry and so comes after the input code. The numbers are the MW_CURSOR_* of sdk/include/mwp_abi.h. */

#include "cursor_data.h"
#include "sdk/include/mwp_abi.h"

typedef struct { const char *const *rows; int w, h, hx, hy; } cursor_shape_t;
#define CUR_SHAPE(lower, UPPER) { cursor_##lower, CURSOR_##UPPER##_W, CURSOR_##UPPER##_H, CURSOR_##UPPER##_HX, CURSOR_##UPPER##_HY }
extern const cursor_shape_t cursor_shapes[MW_CURSOR_COUNT];

extern int cursor_busy;
int cursor_pick(int x, int y);    /* ui/cursor_ctx.h */

void draw_cursor_shape(int x, int y, const char *const *rows, int nrows);

/* POINTER TRAILS (Settings > Mouse > Motion, 1.1-alpha-14): with cursor_trail_n > 0 the last cursor_trail_n positions, sampled every 28 ms, are drawn as
 * ghost copies of the pointer behind it (the newest sample is the pointer's own place, so n samples show n-1 ghosts). Stand still and they all sit under the real pointer, so it is just one pointer again. */
extern int cursor_trail_n;

u32 mwp_sys_ticks_ms(void);                                  /* mwp_api2.h: the millisecond clock */

void draw_cursor(int x, int y);

#endif
