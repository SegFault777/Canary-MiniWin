/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_MENUBAR_H
#define MW_UI_MENUBAR_H
#include "gfx/font/font_ko.h"
#include "lib/lang/lang.h"

/* ui/menubar.h -- the menu bar MiniShell, MiniWeb and MiniFiles show under their title bar, and its drop-downs.
 *
 * Notepad has had a menu bar since the beginning, but it is wired to that one window. This one is a widget: an app describes
 * its menus as DATA (a title and some items, each in English and Korean) and gets drawing, hit-testing and the open/close
 * state for free; what each item DOES stays the app's business -- mb_click() just says which (menu, item) was chosen.
 * Every app has menus that fit what it is (the shell's are about the screen and the disks, the browser's about pages and
 * sites, the file manager's about files), not a copy of Notepad's File/Edit/Help.
 *
 * Only one drop-down is open on the whole desktop at a time (mb_owner is the window id that owns it, -1 = none), which
 * is also how it closes itself when a click lands in another window. Mouse only: no keyboard accelerators yet. */

#define MB_H          (FONT_CELL + 4)           /* the bar: text + separator line */
#include "drivers/input/pointer.h"          /* mx, my: the pointer */
#define MB_ITEM_H     15
#define MB_MAX_MENUS  5
#define MB_MAX_ITEMS  14

/* One label (title or item). `fl` and `help` are optional (items only): MBF_SEP draws a separator line above the item, MBF_BOLD is the default
 * action (Windows 95 shows it in bold), MBF_OFF greys the item out -- it does nothing and stays open when clicked (an honest \"not built yet\").
 * `help` is the line the window's status bar shows while the pointer is on the item. */
#define MBF_SEP   1
#define MBF_BOLD  2
#define MBF_OFF   4
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"   /* most items are just { en, ko }; fl and help default to 0 */
typedef struct { const char *en, *ko; int fl; const char *help; } mb_txt_t;
typedef struct { mb_txt_t title; int n; mb_txt_t item[MB_MAX_ITEMS]; } mb_menu_t;

extern int mb_owner;
extern int mb_menu_open;

static inline const char *mb_str(const mb_txt_t *x) { return (sys_language == LANG_KOREAN && x->ko) ? x->ko : x->en; }
static inline void mb_close(void) { mb_owner = -1; mb_menu_open = -1; }

static inline int mb_title_w(const mb_menu_t *m) { return ko_string_width(mb_str(&m->title)) + 14; }
static inline int mb_title_x(const mb_menu_t *menus, int i, int wx) {
    int x = wx + 3;
    for (int k = 0; k < i; k++) x += mb_title_w(&menus[k]);
    return x;
}
static inline int mb_drop_w(const mb_menu_t *m) {
    int w = 60;
    for (int i = 0; i < m->n; i++) { int iw = ko_string_width(mb_str(&m->item[i])) + 16 + ((m->item[i].fl & MBF_BOLD) ? 1 : 0); if (iw > w) w = iw; }
    return w;
}
#define MB_SEP_H 6                                  /* the gap a separator line adds above an item */
/* Top of item i's row inside a drop-down whose frame starts at y (a separator's gap is above the row). */
static inline int mb_item_y(const mb_menu_t *m, int i, int y) {
    int t = y + 1;
    for (int k = 0; k <= i; k++) { if (m->item[k].fl & MBF_SEP) t += MB_SEP_H; if (k < i) t += MB_ITEM_H; }
    return t;
}
static inline int mb_drop_h(const mb_menu_t *m) { return mb_item_y(m, m->n - 1, 0) + MB_ITEM_H + 1; }

/* The narrowest a window with this menu bar may be dragged to: every title fits, so the rightmost button is always on show (1.1-alpha-14).
 * (3 pixels of border on the left, the same on the right.) */
static inline int mb_bar_min_w(const mb_menu_t *menus, int n) {
    int w = 6;
    for (int i = 0; i < n; i++) w += mb_title_w(&menus[i]);
    return w;
}

/* The bar itself (call right after the title bar; the app's own content starts MB_H lower). */
void mb_draw_bar(int owner, int wx, int wy, int ww, const mb_menu_t *menus, int n);
/* The open drop-down, if this window owns it. Draw it LAST so it sits on top of the app's content. */
void mb_draw_drop(int owner, int wx, int wy, const mb_menu_t *menus, int n);

/* The help line of the item under the pointer in this window's open drop-down (for the status bar), or 0. */
const char *mb_hover_help(int owner, int wx, int wy, const mb_menu_t *menus, int n);

/* A left click at (px,py). Returns 1 if the menu machinery took it (the app should do nothing else with it):
 *   *item_out >= 0  an item was chosen: (*menu_out, *item_out)
 *   *item_out == -1 a menu title was clicked (opened/closed/switched) or the click was swallowed by the bar
 * Returns 0 if the click is not the menu's business -- after closing this window's open drop-down, if there was one. */
int mb_click(int owner, int wx, int wy, int ww, const mb_menu_t *menus, int n, int px, int py, int *menu_out, int *item_out);
#endif
