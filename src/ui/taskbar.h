/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_TASKBAR_H
#define MW_UI_TASKBAR_H

/* ui/taskbar.h -- taskbar drawing and hit-testing (pills, glyphs, Start button, clock slot).
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * Taskbar drawing + hit-testing  (1.1-alpha-14: the Windows 95 way)
 * ============================================================ */
/* EVERY open window has a button on the taskbar, in the order the windows were opened (a button keeps its place when its window is
 * minimized and restored). Buttons are plain buttons -- icon and title, no minimise / restore / close glyphs on them:
 *   - the window in front (open, not minimized) is the PRESSED one: sunken, with the dithered face of a pressed 95 button;
 *   - clicking the pressed button minimizes its window (the button pops up);
 *   - clicking a button whose window is minimized restores it and brings it to the front (it is now the pressed one);
 *   - clicking the button of a window that is open but behind another brings it to the front -- the pressed look moves with it:
 *     the button that was pressed pops up, this one goes down.
 * The buttons shrink to fit as more windows pile up, the same way real taskbars do. */
#define TASKBTN_GAP    2
#define TASKBTN_MAXW   124
#define TASKBTN_MINW   26

/* The window whose button is pressed: the front-most one that is open and not minimized (-1 if every window is minimized or closed). */
int taskbar_active_id(void);

void draw_taskbar(void);

int start_button_hit(int px, int py);

/* The id of the window whose taskbar button contains (px,py), using the exact same layout draw_taskbar() just drew -- or -1. */
int taskbar_button_hit(int px, int py);

#endif
