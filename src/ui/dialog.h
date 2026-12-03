/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_DIALOG_H
#define MW_UI_DIALOG_H
#include "kernel/types.h"
#include "lib/string/util.h"
#include "ui/theme.h"
#include "ui/window.h"

/* ui/dialog.h -- dialogs that are windows (1.1-alpha-14).
 *
 * Notepad's "Save changes?", Save As and Help boxes and MiniWeb's About box used to be drawn INSIDE their owner's window and swallow every
 * click and key until answered. They are real windows now. Each has a slot in dlg_wins[] (ui/window.h) and a window id from WIN_ID_DLG up
 * (apps/notepad/windows.h), so everything that works for any other window works for them:
 *   - a title bar you drag, and the _ [] X buttons (maximized, the contents stay their size and sit in the middle of the screen);
 *   - a place in the z-order: clicking one brings it to the front, and it never falls behind its owner;
 *   - a button on the taskbar, with the dialog's title and icon; minimize it and the button brings it back.
 * What makes it a DIALOG is the owner: while a question is open its owner window is disabled -- a click on it only brings the question
 * forward (dlg_activate), keys go to the question, nothing else in the owner reacts. Other windows stay fully usable.
 *
 * The questions themselves still live in their owners (notepad_t.confirm_mode, web_about_open): dlg_poll() looks at them once per frame and
 * opens or closes the window to match, so none of the many places that start or answer a question needed to change.
 * The contents are drawn and hit-tested by the owners' own code (apps/notepad/dialogs.h, apps/web/view.h), measured from dlg_ox/dlg_oy. */

const char *dlg_title(int slot);
int dlg_icon(int slot);

/* Once per pass of the main loop (and at the start of every frame): open the windows of the questions that were asked, close the ones that
 * were answered. A new dialog appears in the middle of its owner (a system question: of the screen) and in front. */
void dlg_poll(void);

/* The open question that disables window `owner` (-1 = none): while there is one, a click or a key meant for the owner goes to it instead. */
int dlg_blocker(int owner);

/* Bring a question forward: what a click on its disabled owner does. A minimized question comes back first. */
void dlg_activate(int slot);

/* ---- the three title bar buttons (the same places every window has them) ---- */
static inline int dlg_min_hit(int s, int px, int py)   { const window_t *w = &dlg_wins[s]; return in_rect(px, py, win_btn_min_x(w, 2),   win_btn_y(w, 1), BTN_W, BTN_H); }
static inline int dlg_max_hit(int s, int px, int py)   { const window_t *w = &dlg_wins[s]; return in_rect(px, py, win_btn_max_x(w, 2),   win_btn_y(w, 1), BTN_W, BTN_H); }
static inline int dlg_close_hit(int s, int px, int py) { const window_t *w = &dlg_wins[s]; return in_rect(px, py, win_btn_close_x(w, 2), win_btn_y(w, 1), BTN_W, BTN_H); }

/* ---- drawing: the window's frame, title bar and buttons; then the owner's own drawing of what is inside ---- */
void dlg_draw(int slot, int mx, int my);

/* ---- the mouse: a left click on the dialog's window ---- */
void dlg_click(int id, int px, int py, u32 now);

/* A title bar button was pressed and let go over the same button: do what it says. */
void dlg_button(int id, int kind);
int dlg_button_still_over(int id, int kind, int px, int py);

void dlg_key(int id, int k);

#endif
