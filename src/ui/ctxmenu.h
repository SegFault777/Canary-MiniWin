/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_CTXMENU_H
#define MW_UI_CTXMENU_H

/* ui/ctxmenu.h -- the right-click ("context") menu: one popup anywhere on the desktop, with an optional one-level submenu (New >, View >).
 * This file is the machinery -- the state, drawing and hit-testing. WHAT a menu holds and what its items do is ui/ctxmenu_actions.h.
 * Items use the same flags as the menu bar (ui/menubar.h): MBF_SEP (a separator above), MBF_BOLD (the default action), MBF_OFF (greyed:
 * not built yet, does nothing and the menu stays open), plus PMF_SUB (an arrow: opens the item's `sub` list while the pointer is on it).
 * Windows 95 look: raised face, one-pixel outline, accent highlight, the help line of the item under the pointer in the status bar. */

#define PMF_SUB     8
#define PM_ITEM_H   15
#define PM_SEP_H    6
#define PM_MAX      14

typedef struct pm_item { const char *en, *ko; int fl; int id; const char *help; const struct pm_item *sub; int sub_n; int ic; } pm_item_t;   /* ic: a small icon (IC_* + 1), 0 = none */

extern int pm_open;

extern int pm_kind;

extern int pm_prog_owner;

extern int pm_prog_result;
extern const char *pm_status_msg;

/* Opens the menu from a const table at (px,py): the copy lands in pm_it, the position is pulled back inside the screen. */
void pm_begin(const pm_item_t *src, int n, int px, int py, int kind, int arg);
void pm_close(void);
void pm_set_off(int i, int off);
void pm_set_sub(int i, const pm_item_t *sub, int n);      /* a submenu built at run time */

/* The item under (px,py), main list or submenu; 0 = none. *inside tells whether the point is on either popup at all. */
const pm_item_t *pm_pick(int px, int py, int *inside);

const char *pm_help(void);

void draw_popup_menu(void);

void pm_run(int kind, int arg, int id);      /* ui/ctxmenu_actions.h */

/* A left click while the menu is open. Always consumed. An item runs and closes the menu; a greyed item or one with a submenu leaves it open;
 * a click anywhere else just closes it. */
void pm_click(int px, int py);

#endif
