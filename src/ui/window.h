/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_WINDOW_H
#define MW_UI_WINDOW_H
#include "ui/theme.h"

/* ui/window.h -- window_t, the five window slots, z-order, geometry, maximize/restore.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * Window state + layout
 *
 * Position/size are runtime fields (not compile-time constants) so the
 * window can be dragged by its title bar and maximized/restored. All
 * drawing and hit-testing below reads from `notepad.x/y/w/h` rather than
 * fixed macros.
 * ============================================================ */
#define WIN_DEFAULT_X   24
#define WIN_DEFAULT_Y   14
#define WIN_DEFAULT_W   320
#define WIN_DEFAULT_H   170
#define MIN_WIN_H       (TITLEBAR_H + FONT_CELL + 6 + 30) /* title + menu + a little edit area */
#define MIN_WIN_W       170                     /* enough for the 3 title bar buttons + a sliver of title text */

/* Maximized geometry: fill the screen above the taskbar entirely. */
#define MAXIMIZED_X 0
#define MAXIMIZED_Y 0
#define MAXIMIZED_W VGA_WIDTH
#define MAXIMIZED_H (VGA_HEIGHT - TASKBAR_H)

/* title bar control buttons: _  []  X, right-aligned, sized to stay
 * comfortably clickable now that everything else on screen grew with
 * the 11px font -- a fat-fingered click target matters more than ever
 * once the whole UI isn't hugging 8px-grid coordinates anymore. */
/* (TITLEBAR_H, BTN_W, BTN_H, BTN_GAP now come from ui/theme.h) */

typedef struct {
    int open;         /* window exists at all (opened from desktop icon) */
    int minimized;    /* currently minimized to the taskbar */
    int maximized;    /* currently maximized to fill the screen above the taskbar */

    /* Current on-screen geometry (the authoritative rect used for drawing
     * and hit-testing whenever the window is visible). While maximized,
     * this is kept equal to the MAXIMIZED_* rect; restoring copies
     * restore_x/y/w/h back into x/y/w/h. */
    int x, y, w, h;

    /* Geometry to snap back to when un-maximizing. */
    int restore_x, restore_y, restore_w, restore_h;
} window_t;

/* SETTING.MWP's window state lives here so the taskbar (which needs to
 * know every window's minimized state) can see it without forward-
 * declaration games. The geometry constants, hit-tests, and drawing code
 * stay grouped with the rest of SETTING.MWP further down. */
#define SETTING_DEFAULT_X   108                  /* (1.1-alpha-14: one size for the whole Control Panel -- the icons and every property sheet -- big enough for the Mouse sheet; */
#define SETTING_DEFAULT_Y   24                   /*  no page resizes or moves the window when it opens) */
#define SETTING_DEFAULT_W   424
#define SETTING_DEFAULT_H   372

extern window_t setting;

/* MINIWEB.MWP's window state, same treatment as setting's above -- a
 * single-instance window_t living here so the taskbar/z-order/generic
 * resize machinery can see it, with the app-specific drawing and hit-
 * testing code grouped further down near draw_web_window(). Tall enough
 * to comfortably fit the URL bar row above the response viewport. */
#define WEB_DEFAULT_X   20
#define WEB_DEFAULT_Y   8
#define WEB_DEFAULT_W   600
#define WEB_DEFAULT_H   430

/* 1.1-alpha-15-u: MiniWeb can be open WEB_MAX = 4 times, but only ONE of them owns the web engine at a time (the engine is one set of static state and one memory region): the
 * OWNER, web_idx. `web_win` and every web_* name mean the owner's. When another MiniWeb window is raised, apps/web/ctx.c puts the owner's engine state away and the new
 * one's back (web_activate()); a window that does not own the engine shows the picture it had when it stopped. */
#define WEB_MAX 4
#define WEB_WIN0(i) { .open = 0, .minimized = 0, .maximized = 0, .x = WEB_DEFAULT_X + 24 * (i), .y = WEB_DEFAULT_Y + 22 * (i), .w = WEB_DEFAULT_W, .h = WEB_DEFAULT_H, \
                      .restore_x = WEB_DEFAULT_X + 24 * (i), .restore_y = WEB_DEFAULT_Y + 22 * (i), .restore_w = WEB_DEFAULT_W, .restore_h = WEB_DEFAULT_H }
extern window_t web_wins[WEB_MAX];
extern int web_idx;
#define web_win (web_wins[web_idx])

/* MiniShell.mwp's window state, same treatment as setting's/web_win's
 * above. Wide enough for ~40 columns of 11px text plus margins -- see
 * this file's Terminal section (further down, past MiniWeb) for the
 * scrollback buffer, command parser, and the actual command table. */
#define TERM_DEFAULT_X   80
#define TERM_DEFAULT_Y   90
#define TERM_DEFAULT_W   468
#define TERM_DEFAULT_H   230

/* 1.1-alpha-15-q: MiniShell can be open several times. The windows are term_wins[0 .. TERM_MAX-1], the same way as the program windows (pw_wins): `term_win` and all the
 * term_* state names (apps/terminal.h) mean the ACTIVE terminal, term_sel. Each one opens a little lower and further right than the one before. */
#define TERM_MAX 4
#define TERM_WIN0(i) { .open = 0, .minimized = 0, .maximized = 0, .x = TERM_DEFAULT_X + 24 * (i), .y = TERM_DEFAULT_Y + 22 * (i), .w = TERM_DEFAULT_W, .h = TERM_DEFAULT_H, \
                       .restore_x = TERM_DEFAULT_X + 24 * (i), .restore_y = TERM_DEFAULT_Y + 22 * (i), .restore_w = TERM_DEFAULT_W, .restore_h = TERM_DEFAULT_H }
extern window_t term_wins[TERM_MAX];
extern int term_sel;
#define term_win (term_wins[term_sel])

/* MINIFILES.MWP, the file manager (apps/minifiles.h) */
#define FILES_DEFAULT_X   40
#define FILES_DEFAULT_Y   36
#define FILES_DEFAULT_W   560
#define FILES_DEFAULT_H   340

/* 1.1-alpha-15-s: MiniFiles can be open several times, like MiniShell: files_wins[0 .. FILES_MAX-1], and `files_win` and all the files_* / fx_* state names of
 * apps/minifiles.h mean the ACTIVE one, files_idx. Each opens a little lower and further right than the one before. */
#define FILES_MAX 4
#define FILES_WIN0(i) { .open = 0, .minimized = 0, .maximized = 0, .x = FILES_DEFAULT_X + 24 * (i), .y = FILES_DEFAULT_Y + 22 * (i), .w = FILES_DEFAULT_W, .h = FILES_DEFAULT_H, \
                        .restore_x = FILES_DEFAULT_X + 24 * (i), .restore_y = FILES_DEFAULT_Y + 22 * (i), .restore_w = FILES_DEFAULT_W, .restore_h = FILES_DEFAULT_H }
extern window_t files_wins[FILES_MAX];
extern int files_idx;
#define files_win (files_wins[files_idx])

/* The window of the program `run` started (apps/progwin.h owns everything else about it). Position is where the first one opens;
 * the size here is the WINDOW's -- its client area (what the program sees as sys.screen_w/h) is 4 pixels less across and
 * TITLEBAR_H + 4 less down. */
#define PW_MAX 4                                                    /* program windows at once (1.1-alpha-14: every program has an address space of its own) */
#define PW_WIN0(i) { .open = 0, .minimized = 0, .maximized = 0, .x = 90 + 26 * (i), .y = 20 + 22 * (i), .w = 444, .h = 395, \
                     .restore_x = 90 + 26 * (i), .restore_y = 20 + 22 * (i), .restore_w = 444, .restore_h = 395 }
extern window_t pw_wins[PW_MAX];
extern int pw_sel;
#define pw_win (pw_wins[pw_sel])

/* 1.1-alpha-14: dialogs are windows. A question a window asks (Notepad's "Save changes?", Save As and Help boxes; MiniWeb's About box) lives
 * in a window of its own: it has a title bar you can drag, _ [] X buttons, a place in the z-order and a button on the taskbar, like any other
 * window -- and its owner is disabled until it is answered (ui/dialog.h). One slot per Notepad window plus one for MiniWeb's About box
 * (DLG_MAX = NOTEPAD_MAX + 5, checked in apps/notepad/windows.h). dlg_nat_w/h is the size of the dialog's own contents (what it measures when it
 * is not maximized); the contents stay that size, centred, when the window is maximized. */
#define DLG_MAX 9
extern window_t dlg_wins[DLG_MAX];
extern int dlg_nat_w[DLG_MAX];
extern int dlg_nat_h[DLG_MAX];

/* Forward declarations: MiniShell and MiniFiles (included before apps/progwin.h) start programs in the window. */
const char *pw_launch(int slot, const char *name);     /* 0 = started, else a sentence saying why not */
const char *pw_launch_args(int slot, const char *name, const char *args);
int pw_run_fullscreen(int slot, const char *name, const char *args, const char **notice);     /* `run -f` in ring 3 (apps/progwin.h) */
const char *prog_name_of(int slot);
int pw_icon_id(void);                                   /* ui/icon16.h id of the program window's icon (apps/progwin.h) */
const char *pw_title(void);                          /* the program window's title, for its task bar button (apps/progwin.h) */
int pw_running(void);

/* ---- title-bar button geometry, shared by every window ----
 * The three buttons (_ [] X) hug the window's top-right corner. `inset_x` is the gap between the window's right
 * edge and the close button, `inset_y` the gap below the top edge: 2 and 1 for Notepad / Web / Terminal; the
 * Setting window has always used 3 and 2 (its frame is a pixel thicker on that side) and keeps doing so. Drawing
 * lives in ui/widgets.h (ui_titlebar_buttons), which takes these positions as plain numbers. */
static inline int win_btn_close_x(const window_t *w, int inset_x) { return w->x + w->w - inset_x - BTN_W; }
static inline int win_btn_max_x(const window_t *w, int inset_x)   { return win_btn_close_x(w, inset_x) - BTN_W - BTN_GAP; }
static inline int win_btn_min_x(const window_t *w, int inset_x)   { return win_btn_max_x(w, inset_x) - BTN_W - BTN_GAP; }
static inline int win_btn_y(const window_t *w, int inset_y)       { return w->y + inset_y; }

#endif
