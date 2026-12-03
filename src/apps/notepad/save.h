/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_NOTEPAD_SAVE_H
#define MW_APPS_NOTEPAD_SAVE_H
#include "apps/notepad/windows.h"
#include "gfx/font/font.h"
#include "gfx/font/font_ko.h"
#include "kernel/types.h"
#include "ui/scrollbar.h"
#include "ui/theme.h"
#include "ui/window.h"

/* apps/notepad/save.h -- save / save-as / new logic shared by the menu, Ctrl+S and the confirm dialog.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * Shared save logic -- used by File>Save, Ctrl+S, and the Yes actions of
 * both the "New" and "close window" confirm dialogs, so saving behaves
 * identically no matter which UI path triggered it.
 * ============================================================ */

/* Builds "SAVED: <filename>" (or its Korean equivalent) into status_buf
 * and returns it. */
const char *format_saved_status(int slot);

#define SAVE_ERR_FULL   (-1)   /* all FS_MAX_FILES slots are occupied */
#define SAVE_ERR_WRITE  (-2)   /* the save itself failed: disk error, or the text is bigger than a file can be */

/* The status-bar text for a failed save_current_document(): "disk full" and "the write failed" are different
 * problems and used to share one (misleading) message. */
const char *save_error_status(int code);

/* Saves active_np->text_buf/active_np->text_len to the slot the current document is bound to,
 * or to the first empty slot if unbound (and binds to it, so subsequent
 * saves of the same still-open document update that slot instead of
 * creating a new file each time). Returns the slot saved to, SAVE_ERR_FULL if
 * all FS_MAX_FILES slots are already occupied ("disk full"), or SAVE_ERR_WRITE if
 * the write did not succeed (the document stays open and unsaved -- see confirm_yes_action()). */
int save_current_document(void);

/* Which notepads[] slot (if any) is currently closed and free to reuse
 * for a newly-opened window -- either a blank "New" document or a
 * double-clicked file. Returns -1 if all NOTEPAD_MAX are already open. */
int find_free_notepad_slot(void);

/* Is a given FS file slot already open in one of the notepad windows?
 * Used so double-clicking a desktop file icon that's already open just
 * focuses the existing window instead of loading a second, independently
 * editable copy of the same file (which would just race on Save). */
int find_notepad_bound_to(int fs_slot);

/* Opens the document in FS slot `slot` in a Notepad window (shared by the desktop file icons and MiniFiles). If it is
 * already open in some window that window is focused instead -- loading a second editable copy would race on Save --
 * and a damaged file is refused rather than opened as truncated text that the next Save would write over the original.
 * Sets the status line; returns 1 if a window now shows the file. */
int open_document_slot(int slot);

/* Shared Yes/No handling for the confirm dialog, used by both mouse
 * clicks and the Y/N keyboard shortcuts. What "Yes"/"No" actually do
 * depends on why the dialog was opened (active_np->confirm_mode). */
/* ---- Save As ---- */
/* Opens the dialog, suggesting the document's current name (or DOC.TXT for one that was never saved). */
void saveas_begin(void);

/* The dialog's Save: validates the name, finds the slot (the document's own if the name is unchanged, a free one for a new
 * name -- Save As makes a COPY and leaves the original alone), writes it and rebinds the window to the new document.
 * A bad or taken name keeps the dialog open so the name can be fixed; a full disk or a failed write closes it with a message. */
void saveas_do(void);

void confirm_yes_action(void);

void confirm_no_action(void);

/* Window-relative button positions, computed from current geometry. */
static inline int btn_close_x(void) { return win_btn_close_x(&active_np->win, 2); }
static inline int btn_max_x(void)   { return win_btn_max_x(&active_np->win, 2); }
static inline int btn_min_x(void)   { return win_btn_min_x(&active_np->win, 2); }
static inline int btn_y(void)       { return win_btn_y(&active_np->win, 1); }

static inline int edit_x(void) { return active_np->win.x + 5; }
static inline int edit_y(void) { return active_np->win.y + TITLEBAR_H + FONT_CELL + 6; }
static inline int edit_w(void) { return active_np->win.w - 10; }
static inline int edit_h(void) { return active_np->win.h - TITLEBAR_H - FONT_CELL - 10; }

/* ---- the text area's wrapping, in ONE place so drawing, the scroll bar and the follow-the-typing logic cannot disagree ----
 * Text wraps at the edge of the area minus the scroll bar. Returns how many rows the text occupies (the row the cursor is in
 * counts, so an empty note has 1); *end_rel gets the cursor's x offset inside its row, in pixels. */
static inline int np_wrap_limit(int area_w) { return area_w - SB_W - FONT_CELL - 4; }
static inline int np_visible_rows(int area_h) { int r = (area_h - 2) / FONT_LINE_H; return r < 1 ? 1 : r; }
/* How far the pen moves after the character at byte i (kerned, 1.1-alpha-14): a Hangul syllable is one full cell; a Latin letter advances
 * font_adv() plus the kern against the next Latin letter on the same row (a '\n' or a Hangul syllable next to it never kerns). With
 * Settings > Text > Kerning off it is one FONT_CELL, exactly as before. np_rows_ex(), np_pos_of(), np_idx_at() and the drawing code in
 * draw.h all walk the text with THIS, so the wrapping, the caret, a click and the painted letters cannot disagree. */
static inline int np_adv(const char *b, u32 len, u32 i, int three) {
    if (three || !font_kerning) return FONT_CELL;
    char c = b[i];
    int k = (i + 1 < len && b[i + 1] != '\n' && ko_utf8_char_len((unsigned char)b[i + 1]) == 1) ? font_kern(c, b[i + 1]) : 0;
    return font_adv(c) + k;
}
int np_rows_ex(const notepad_t *np, int area_w, int *end_rel);
static inline int np_rows(const notepad_t *np, int area_w) { return np_rows_ex(np, area_w, 0); }

#endif
