/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_SCROLL_TARGETS_H
#define MW_UI_SCROLL_TARGETS_H
#include "apps/notepad/windows.h"

/* ui/scroll_targets.h -- the wiring between the scroll bar widget (ui/scrollbar.h) and the windows that scroll. Each window
 * contributes two tiny callbacks -- "where is your bar and what does it show" and "this is the new position" -- and
 * sb_register_all() hands them to the widget. Nothing else about scrolling lives in the apps: not the arrows, the thumb,
 * the dragging or the wheel. Included after every app (it needs their state) and before sys/boot.h (which registers). */

/* ---- Notepad: wrapped text rows, one pair of callbacks per window (the callbacks carry no window number) ---- */

void sb_register_all(void);
#endif
