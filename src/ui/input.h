/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_INPUT_H
#define MW_UI_INPUT_H
#include "kernel/types.h"

/* ui/input.h -- the desktop's input handling: the mouse (clicks, drags, buttons, menus, icons) and the keyboard routing.
 * (Split out of kmain() in pre-29; still one translation unit -- see the module map in kernel.c.) */

/* ---- input state (these were locals of kmain's loop) ---- */
#include "drivers/input/pointer.h"          /* mx, my: the pointer (defined in drivers/input/pointer.c) */

extern u32 tick;

/* double_click_window (apps/setting.h) is the double-click time in ticks; Settings > Mouse picks it. */

/* Window-drag state: while dragging, we track which window id is
 * being dragged (-1 = none) and the offset from that window's
 * top-left corner to the point the user grabbed, so the window
 * follows the cursor without "snapping" its corner to it. One shared
 * mechanism now covers every Notepad window AND Setting, instead of
 * a separate pair of variables per window. */

/* One poll of the mouse: moves the pointer, then dispatches presses, drags and releases to whatever is under it. */
void handle_mouse(void);

/* One poll of the keyboard: routes the key to the topmost window (page scrolling, text entry, dialogs, shortcuts). */
void handle_keyboard(void);

#endif
