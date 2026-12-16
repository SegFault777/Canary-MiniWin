/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_NOTEPAD_WINDOWS_H
#define MW_APPS_NOTEPAD_WINDOWS_H
#include "fs/mwfs/fs.h"
#include "fs/mwfs/mwfs.h"
#include "kernel/types.h"
#include "ui/textfield.h"
#include "ui/window.h"

/* apps/notepad/windows.h -- the NOTEPAD_MAX Notepad windows: state, creation, focus, per-window text buffers.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * Multiple Notepad windows
 *
 * Up to NOTEPAD_MAX independent Notepad windows can be open at once
 * (matches FS_MAX_FILES -- also just a sane cap for how many overlapping
 * windows make sense on a 320x200 screen). Each one carries its own
 * geometry, its own document buffer, its own bound-file slot, its own
 * File-menu-open flag, and its own Save-changes confirm dialog state --
 * none of that is shared between windows anymore.
 *
 * Every Notepad-specific helper function below (draw_window(),
 * btn_min_x(), file_label_hit(), save_current_document(), ...) reads and
 * writes through a single scratch pointer, `active_np`, rather than
 * taking a notepad_t* parameter directly. Whichever bit of code is about
 * to draw, click-test, or type into a particular window sets active_np
 * first. This is a deliberately simple "current context" pattern instead
 * of threading a pointer through a couple dozen function signatures --
 * there's only ever one Notepad window being drawn, clicked, or typed
 * into at any given instant anyway, even though up to four can exist.
 * ============================================================ */
#define NOTEPAD_MAX 4

typedef struct {
    window_t win;
    int id;                          /* index into notepads[] -- set once at boot */
    char text_buf[FS_MAX_FILE_BYTES];
    u32  text_len;
    int  bound_slot;                 /* which FS slot this document is saved to, -1 = unbound */
    int  file_menu_open;
    int  confirm_mode;               /* CONFIRM_NONE / CONFIRM_NEW / CONFIRM_CLOSE / CONFIRM_SAVEAS, this window's own */
    char saveas_name[FS_NAME_MAXLEN + 1];   /* the Save As dialog's file-name field */
    int  saveas_len;
    tf_t saveas_tf;                         /* ... and its caret and selection (ui/textfield.h) */
    int  scroll;                     /* first visible wrapped row of the text */
    u32  scroll_len;                 /* text_len when the view last followed the typing (see draw_window) */
    u32  caret, anchor;              /* the text cursor (a byte index, always on a character boundary) and the other end of the selection: the selection is [min, max) of the two, empty when they are equal */
    int  sel_drag;                   /* the left button is down and the mouse is extending the selection */
    u32  scroll_caret;               /* the caret when the view last followed it */
    int  typing;                     /* the last thing done was typing (so the next keystroke needs no new undo snapshot) */
    int  undo_valid;
    u32  undo_len;
    char undo_buf[FS_MAX_FILE_BYTES];   /* the text as it was before the last edit; Edit > Undo swaps it with the current text, so Undo twice is Redo */
    int  info_kind;                  /* CONFIRM_INFO: 1 = Keys, 2 = About */
} notepad_t;

extern notepad_t *notepads;
extern notepad_t *active_np;

/* ------------------------------------------------------------
 * Window IDs + z-order (stacking) + minimize-order (taskbar layout)
 *
 * A "window id" is just 0..NOTEPAD_MAX-1 for notepads[id], or
 * WIN_ID_SETTING for the Setting window, WIN_ID_WEB for the MiniWeb
 * browser window, or WIN_ID_TERMINAL for MiniShell.mwp -- one small
 * integer namespace covering every top-level window in the OS, so the
 * taskbar, z-order, and focus-on-click logic can all treat "which
 * window" generically instead of hardcoding every app by name at every
 * call site.
 * ------------------------------------------------------------ */
#define WIN_ID_SETTING  NOTEPAD_MAX
#define WIN_ID_WEB      (NOTEPAD_MAX + 1)     /* the FIRST of WEB_MAX MiniWeb windows: WIN_ID_WEB + 0 .. WEB_MAX - 1 (1.1-alpha-15-u) */
#define WIN_ID_TERMINAL (NOTEPAD_MAX + 1 + WEB_MAX)     /* the FIRST of TERM_MAX MiniShell windows: WIN_ID_TERMINAL + 0 .. TERM_MAX - 1 (1.1-alpha-15-q) */
#define WIN_ID_FILES    (NOTEPAD_MAX + 1 + WEB_MAX + TERM_MAX)     /* the FIRST of FILES_MAX MiniFiles windows: WIN_ID_FILES + 0 .. FILES_MAX - 1 (1.1-alpha-15-s) */
#define WIN_ID_PROG     (NOTEPAD_MAX + 1 + WEB_MAX + TERM_MAX + FILES_MAX)     /* the FIRST of PW_MAX program windows (apps/progwin.h): WIN_ID_PROG + 0 .. PW_MAX - 1, one per running program */
#define WIN_ID_COUNT    (NOTEPAD_MAX + 1 + WEB_MAX + TERM_MAX + FILES_MAX + PW_MAX)
#define PW_IS(id)       ((id) >= WIN_ID_PROG && (id) < WIN_ID_PROG + PW_MAX)
#define WEB_IS(id)      ((id) >= WIN_ID_WEB && (id) < WIN_ID_WEB + WEB_MAX)
#define TERM_IS(id)     ((id) >= WIN_ID_TERMINAL && (id) < WIN_ID_TERMINAL + TERM_MAX)
#define FILES_IS(id)    ((id) >= WIN_ID_FILES && (id) < WIN_ID_FILES + FILES_MAX)
/* ui/scrollbar.h: a window's scroll bar is registered under its window id (vertical) and SB_H_BASE + its id (horizontal, SB_H_BASE = 32, below SB_MAX_TARGETS = 64); the
 * widgets have owner ids of their own, 24 (list box), 25 (drop-down) and 26..29 (the folder trees of the MiniFiles windows). So every window id is below 24 and the
 * horizontal owners (32 + id) stay below the dialogs. (1.1-alpha-15-s: the owners used to be 13, 14 and 15 and the window ids had to stay under 13 -- that is what stopped
 * MiniFiles from being opened more than once.) */
_Static_assert(WIN_ID_COUNT <= 24, "window ids are scroll-bar owner ids (ui/scrollbar.h): there is room for 24 below the widgets' owners");
/* Dialog windows (ui/dialog.h): ids from 64 up, past every scroll-bar owner id (ui/scrollbar.h ignores owners >= SB_MAX_TARGETS = 64), so a dialog
 * can never be mistaken for a window with a scroll bar. Slot i < NOTEPAD_MAX is the dialog of Notepad window i, slot DLG_WEB is MiniWeb's About box.
 * Per-window tables (z-order, taskbar order, minimize order) are indexed by win_slot(id): the plain ids first, the dialogs after them. */
#define WIN_ID_DLG      64
#define DLG_WEB         NOTEPAD_MAX                 /* MiniWeb's About box */
#define DLG_DISP        (NOTEPAD_MAX + 1)           /* "Keep this screen size?" (and the "cannot show that size" notice): the system's, no owner window */
#define DLG_DPASK       (NOTEPAD_MAX + 2)           /* Display Properties: "restart to use the new screen area?" -- owner: Setting */
#define DLG_FNTASK      (NOTEPAD_MAX + 3)           /* Fonts: "this font is very small, use it anyway?" -- owner: Setting */
#define DLG_ADDFONT     (NOTEPAD_MAX + 4)           /* Fonts: Install New Font / Add Fonts -- owner: Setting */
#define DLG_IS(id)      ((id) >= WIN_ID_DLG && (id) < WIN_ID_DLG + DLG_MAX)
#define WIN_SLOTS       (WIN_ID_COUNT + DLG_MAX)
_Static_assert(DLG_MAX == NOTEPAD_MAX + 5, "one dialog slot per Notepad window plus the five others above");
static inline int win_slot(int id)    { return DLG_IS(id) ? WIN_ID_COUNT + (id - WIN_ID_DLG) : id; }
static inline int win_id_at(int slot) { return slot < WIN_ID_COUNT ? slot : WIN_ID_DLG + (slot - WIN_ID_COUNT); }
static inline int dlg_owner_id(int slot) {                                                              /* the window a dialog belongs to (and blocks); -1 = none */
    return slot < NOTEPAD_MAX ? slot : slot == DLG_WEB ? WIN_ID_WEB : slot == DLG_DISP ? -1 : WIN_ID_SETTING;
}
/* Where a dialog's own contents begin: the dialog's window, or -- when it is maximized -- the middle of it. The dialogs' drawing and
 * hit-testing (apps/notepad/dialogs.h, file_menu.h, apps/web/view.h) measure everything from this corner, so they work the same either way. */
static inline int dlg_ox(int slot) { const window_t *w = &dlg_wins[slot]; return w->x + (w->w - dlg_nat_w[slot]) / 2; }
static inline int dlg_oy(int slot) { const window_t *w = &dlg_wins[slot]; return w->y + (w->h - dlg_nat_h[slot]) / 2; }
const char *dlg_title(int slot);          /* ui/dialog.h */
int dlg_icon(int slot);
static inline void term_select(int win_id) { term_sel = win_id - WIN_ID_TERMINAL; }      /* makes the term_* names mean the MiniShell window `win_id`: the ACTIVE one, until the next call */
static inline int  term_id(void)         { return WIN_ID_TERMINAL + term_sel; }                                     /* the window id of the active MiniShell */
static inline int  term_push(int win_id) { int old = term_sel; term_sel = win_id - WIN_ID_TERMINAL; return old; }   /* a short look at another MiniShell (drawing it, its scroll bar, a poll) ... */
static inline void term_pop(int old)     { term_sel = old; }                                                          /* ... and back to the active one */
static inline int  web_id(void)            { return WIN_ID_WEB + web_idx; }                                           /* the window id of the MiniWeb that owns the engine */
static inline void files_select(int win_id) { files_idx = win_id - WIN_ID_FILES; }      /* makes the files_* / fx_* names mean the MiniFiles window `win_id`: the ACTIVE one, until the next call */
static inline int  files_id(void)          { return WIN_ID_FILES + files_idx; }                                       /* the window id of the active MiniFiles */
static inline int  files_push(int win_id)  { int old = files_idx; files_idx = win_id - WIN_ID_FILES; return old; }   /* a short look at another MiniFiles (drawing it, its scroll bar, a poll) ... */
static inline void files_pop(int old)      { files_idx = old; }                                                         /* ... and back to the active one */
static inline void pw_select(int win_id) { pw_sel = win_id - WIN_ID_PROG; }      /* makes `pw` / `pw_win` mean the program window `win_id` */

int win_is_open(int id);
int win_is_minimized(int id);
window_t *win_ptr(int id);

/* z_order[0..z_count-1] lists every currently-OPEN window id, back
 * (bottom) to front (top). Closing a window removes it; clicking one
 * (or opening/restoring it) moves it to the end, i.e. the front -- the
 * entire "clicking a window brings it to the front" feature is just
 * these three tiny functions plus render_frame() drawing in this order
 * and the click-handler hit-testing in reverse. */
extern int z_order[WIN_SLOTS];
extern int z_count;

void win_z_remove(int id);

void win_fit_screen(window_t *w);
void win_z_raise(int id);

/* ------------------------------------------------------------
 * Title-bar button press state -- shared by every _/[]/X button in the
 * OS (Notepad's, Setting's, and the Warning dialog's lone X). Pressing
 * one down doesn't fire it immediately anymore: it just "arms" that
 * specific button (kind + which window) and the button's own bevel
 * flips to a sunken look. The action only actually happens when the
 * mouse button is RELEASED while still over that same button -- the
 * same press-hold-release contract every real button widget uses, and
 * releasing anywhere else (drag off first) quietly cancels it.
 * ------------------------------------------------------------ */
#define BTN_NONE          0
#define BTN_MIN           1
#define BTN_MAX           2
#define BTN_CLOSE         3
#define BTN_WEB_GO        5  /* the URL bar's GO button -- always WIN_ID_WEB,
                              * but tracked the same press-hold-release
                              * way as every other button here so a drag-
                              * off cancels it instead of firing early */

/* Window-drag state: which window id is being dragged by its title bar (-1 = none) and the offset from its top-left corner to the point that
 * was grabbed, so it follows the pointer without its corner snapping to it. One mechanism for every window and every dialog (ui/input.h moves it). */
extern int dragging_id;
extern int drag_offset_x;
extern int drag_offset_y;

extern int pressed_btn_kind;
extern int pressed_btn_win;

/* (draw_bevel_button() lives in ui/widgets.h now, as ui_bevel().) */

void win_minimize(int id);
void win_restore(int id);

/* Actual body of ime_cycle_next(), forward-declared above -- now that
 * notepad_t exists, it can flush a syllable mid-switch into whichever
 * window currently has keyboard focus. */
void ime_cycle_next(void);

#endif
