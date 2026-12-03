/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_NOTEPAD_MENUS_H
#define MW_APPS_NOTEPAD_MENUS_H
#include "ui/menubar.h"

/* apps/notepad/menus.h -- Notepad's menu bar (File, Edit, Help), described as data for ui/menubar.h, and what each item does.
 * (Until alpha-11 only File worked, with its own hand-written drop-down; Edit and Help were labels.)
 *
 * THE EDITING MODEL, said plainly: Notepad has always typed at the END of the text -- there is no caret to move and no way to point
 * into the middle of it. A selection therefore has one useful shape: all of it. So *Select All* highlights the whole text, and Cut,
 * Copy and Delete work on it; typing or Backspace while it is selected replaces/deletes it, exactly as in any editor; Paste appends
 * the clipboard (replacing the text first when everything is selected). Undo keeps ONE snapshot -- the text as it was before the
 * last edit (a run of typing counts as one edit) -- and swaps it with the current text, so Undo twice is Redo.
 *
 * The clipboard is the OS one (clipboard.h), shared with programs. */

extern const mb_menu_t np_menus[3];
#define NP_MENU_N 3

void np_edit_undo(void);
void np_edit_copy(int cut);
void np_edit_paste(void);
void np_edit_delete(void);
void np_edit_select_all(void);

/* The chosen item of the menu bar; active_np is the window the menu belongs to. */
void np_menu_action(int menu, int item);

/* Ctrl+key accelerators. Returns 1 if the key was one of them. */
int np_ctrl_key(char c);

/* Called for every typed key BEFORE it edits the text: a selection is replaced (or, for Backspace, deleted) and the first key of a
 * run of typing takes the undo snapshot. Returns 1 when the key has been fully handled here (Backspace over a selection). */
int np_before_typing(char c);

/* The Delete key, and the keys that move the caret (Shift extends the selection). Returns 1 if the key was one of them. */
int np_key_nav(int k);

#endif
