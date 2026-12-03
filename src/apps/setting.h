/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_SETTING_H
#define MW_APPS_SETTING_H
#include "gfx/font/font.h"
#include "kernel/types.h"
#include "lib/lang/lang.h"
#include "ui/menubar.h"
#include "ui/theme.h"
#include "ui/window.h"

/* apps/setting.h -- SETTING.MWP, laid out like the Windows 95 Control Panel (1.1-alpha-13): a grid of big icons with their names under
 * them, one per kind of setting; double-click one (or select it and press Enter) and its page opens in the same window, with a Back
 * button. The page lines are the same as in alpha-12: language / keyboard (IME) / date and time / display / mouse / sounds / text / system / power.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * SETTING.MWP window -- SYSTEM > Language / IME.
 *
 * Reuses window_t, and now (per popular demand) supports minimize and
 * maximize exactly like Notepad's window does -- same three-button
 * title bar, same taskbar-pill-when-minimized treatment, just its own
 * independent state and its own taskbar slot. (setting's window_t
 * itself, and its default-geometry constants, live up near notepad's
 * declaration -- see the comment there for why.)
 * ============================================================ */
#define SETTING_ROW_GAP     18
#define SETTING_MAX_LINES   12
#define CP_CELL_W           100  /* one icon cell: the 32x32 icon with its name under it (two lines at most) */
#define CP_CELL_H           74
#define CP_STATUS_H         15

/* The control-panel items, in the order Windows 95 sorts them (by name). Each opens the page of the same number. */
enum { SP_DATETIME, SP_DISPLAY, SP_KEYBOARD, SP_MOUSE, SP_POWER, SP_REGIONAL, SP_SOUND, SP_SYSTEM, SP_TEXT, SP_COUNT };
typedef struct { mb_txt_t name; mb_txt_t desc; const char *icon; } cp_item_t;

#ifndef SKO
#define SKO(en, ko) (sys_language == LANG_KOREAN ? (ko) : (en))   /* (also used by ui/startmenu.h, so it is defined in sys/lang.h now) */
#endif

extern int setting_page;
extern int setting_sel;
extern int setting_gscroll;

extern int setting_scroll;
extern int setting_hscroll;
extern int setting_armed;
extern int setting_desk_idx;

void system_restart(void);        /* sys/power.h, included later */
void system_shutdown(void);

static inline int setting_btn_close_x(void) { return win_btn_close_x(&setting, 3); }
static inline int setting_btn_max_x(void)   { return win_btn_max_x(&setting, 3); }
static inline int setting_btn_min_x(void)   { return win_btn_min_x(&setting, 3); }
static inline int setting_btn_y(void)       { return win_btn_y(&setting, 2); }

int setting_close_hit(int px, int py);
int setting_min_hit(int px, int py);
int setting_max_hit(int px, int py);

/* Draggable part of the title bar -- the whole bar except its three
 * buttons, same idea as Notepad's titlebar_drag_hit(). */
int setting_titlebar_drag_hit(int px, int py);

typedef struct { const char *en, *ko; u32 bg, fg; } setting_desk_s;
extern const setting_desk_s setting_desk[6];
#define SETTING_DESK_N 6
void setting_desk_apply(void);

extern u32 double_click_window;

/* ================================================================ geometry
 * The window, top to bottom: title bar, menu bar, the body (the icon grid, or an open page), the status bar. */
static inline int setting_body_y(void)   { return setting.y + TITLEBAR_H + MB_H + 1; }
static inline int setting_status_y(void) { return setting.y + setting.h - 3 - CP_STATUS_H; }

/* the icon grid: a sunken white field with the icons in rows, as many to a row as fit (they re-flow when the window is resized) */
typedef struct { int fx, fy, fw, fh, cols, rows, vis, vbar; } cp_grid_t;
void cp_grid(cp_grid_t *g);
static inline int cp_cell_x(const cp_grid_t *g, int i) { return g->fx + 2 + (i % g->cols) * CP_CELL_W; }
static inline int cp_cell_y(const cp_grid_t *g, int i) { return g->fy + 2 + (i / g->cols - setting_gscroll) * CP_CELL_H; }
int cp_cell_at(const cp_grid_t *g, int mx, int my);

/* an open page: a header (Back button, the item's icon and name) over the lines; the lines scroll in both directions when they must */
#define CP_HDR_H 62
typedef struct { int x, y, w, h, n, rows, cols, maxc, maxpx, vbar, hbar; } setting_view_t;
static inline int cp_back_x(void) { return setting.x + 8; }
static inline int cp_back_y(void) { return setting_body_y() + 6; }
#define CP_BACK_W 72
#define CP_BACK_H 18
void setting_view(setting_view_t *v);

#include "apps/setting_dt.h"   /* the Date/Time Properties sheet (needs the geometry above) */
#include "apps/setting_mouse.h" /* the Mouse Properties sheet: Buttons, Pointers, Motion, General (needs setting_dt.h's group and tab helpers) */

#include "apps/setting_display.h" /* the Display Properties sheet: Background, Settings (the screen area) -- and the "Keep this screen size?" question after a restart */
#include "apps/setting_font.h" /* the Fonts folder (Control Panel > Font): the faces as icons, a preview, "Use as System Font", kerning */
#include "apps/setting_addfont.h" /* the Add Fonts dialog of the Fonts folder: install TrueType fonts from any folder or drive */

/* ================================================================ the menu bar */
#define SETTING_MENU_N 3

const mb_menu_t *setting_menu_list(void);
void setting_open_item(int i);
void setting_menu_action(int menu, int item);

void draw_setting_window(void);

/* ================================================================ input */
/* A click inside the window (the title bar buttons and the menu bar are handled by the caller). Returns 0 = not mine, 1 = handled,
 * 2 = "keep at least one IME" (the caller shows that message), 3 = the language changed (the caller refreshes the status line).
 * `now` is the tick counter, for telling a double click from two single ones. */
int setting_click(int mx, int my, u32 now);

/* the keyboard (the window has the focus): arrows move the selection, Enter opens it; Esc / Backspace / Left in a page go back */
void setting_key(int k);

#endif
