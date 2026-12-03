/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_CURSOR_CTX_H
#define MW_UI_CURSOR_CTX_H

/* ui/cursor_ctx.h -- which pointer shape fits where the pointer is (1.1-alpha-14). Called every frame by draw_cursor() (ui/cursor.h), so it only
 * LOOKS: nothing here changes state. In order of priority:
 *   a window being resized      -> the resize arrow of the edge being dragged
 *   a window being dragged      -> the four-way "move" arrow
 *   a system-wide busy state    -> the hourglass (cursor_busy)
 *   an open pop-up menu         -> a "no" sign over a greyed-out entry, the arrow elsewhere
 *   the edge of a window        -> the resize arrow for that edge (a window that is maximized has none)
 *   a text area / field         -> the I-beam: Notepad's text, MiniShell's input line, MiniWeb's address bar and its text boxes
 *   a link, button or <summary> -> the hand (MiniWeb); MiniWeb while it is fetching a page -> the arrow with an hourglass
 *   a program's window          -> whatever the program asked for with set_cursor() (arrow if nothing)
 * Needs the input code (dragging_id), every app's geometry helpers, ui/ctxmenu.h and apps/progwin.h. */

int cursor_pick(int x, int y);

#endif
