/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_NOTEPAD_DRAW_H
#define MW_APPS_NOTEPAD_DRAW_H
#include "ui/window.h"

/* apps/notepad/draw.h -- drawing a Notepad window (title bar, menu bar, text area, caret).
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

void draw_window(void);

/* Is (px,py) over the draggable part of the title bar -- i.e. the title
 * bar itself, but not over any of the three control buttons? */
int titlebar_drag_hit(int px, int py);

/* Generic maximize/restore -- works on any window_t, so both Notepad and
 * SETTING.MWP's window can share one implementation instead of two
 * copies of the same four assignments. */
void maximize_window(window_t *w);

void unmaximize_window(window_t *w);

#endif
