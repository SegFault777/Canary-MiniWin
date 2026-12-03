/* SPDX-License-Identifier: GPL-3.0-only */
/* menubar.c -- the definitions of ui/menubar.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/menubar.h"
#include "drivers/console/vga.h"
#include "drivers/input/pointer.h"
#include "gfx/font/font.h"
#include "gfx/font/font_ko.h"
#include "kernel/types.h"
#include "lib/string/util.h"
#include "ui/theme.h"
#include "ui/widgets.h"

int mb_owner = -1;                       /* window id whose drop-down is open, -1 = none */

int mb_menu_open = -1;                   /* which of its menus */

/* The bar itself (call right after the title bar; the app's own content starts MB_H lower). */
void mb_draw_bar(int owner, int wx, int wy, int ww, const mb_menu_t *menus, int n) {
    int y = wy + TITLEBAR_H + 1;
    bb_fillrect(wx + 1, y, ww - 2, MB_H - 1, TH_FACE);
    for (int i = 0; i < n; i++) {
        int open = (mb_owner == owner && mb_menu_open == i);
        int x = mb_title_x(menus, i, wx), w = mb_title_w(&menus[i]);
        u32 fg = ui_item(x, y, w - 2, MB_H - 1, open);
        ko_draw_mixed_string(x + 6, y + 2, mb_str(&menus[i].title), fg);
    }
    ui_hline(wx + 1, y + MB_H - 1, ww - 2, TH_SHADOW);
}

/* The open drop-down, if this window owns it. Draw it LAST so it sits on top of the app's content. */
void mb_draw_drop(int owner, int wx, int wy, const mb_menu_t *menus, int n) {
    if (mb_owner != owner || mb_menu_open < 0 || mb_menu_open >= n) return;
    const mb_menu_t *m = &menus[mb_menu_open];
    int x = mb_title_x(menus, mb_menu_open, wx), y = wy + TITLEBAR_H + MB_H, w = mb_drop_w(m);
    bb_fillrect(x, y, w, mb_drop_h(m), TH_FACE);
    bb_rect(x, y, w, mb_drop_h(m), TH_OUTLINE);
    for (int i = 0; i < m->n; i++) {
        int iy = mb_item_y(m, i, y), fl = m->item[i].fl;
        if (fl & MBF_SEP) { ui_hline(x + 2, iy - MB_SEP_H / 2 - 1, w - 4, TH_SHADOW); ui_hline(x + 2, iy - MB_SEP_H / 2, w - 4, TH_LIGHT); }
        const char *label = mb_str(&m->item[i]);
        if (fl & MBF_OFF) {                                                   /* greyed: an embossed label, no highlight */
            ko_draw_mixed_string(x + 9, iy + 3, label, TH_LIGHT);
            ko_draw_mixed_string(x + 8, iy + 2, label, TH_SHADOW);
            continue;
        }
        int hover = in_rect(mx, my, x + 1, iy, w - 2, MB_ITEM_H);
        u32 fg = ui_item(x + 1, iy, w - 2, MB_ITEM_H, hover);
        ko_draw_mixed_string(x + 8, iy + 2, label, fg);
        if (fl & MBF_BOLD) ko_draw_mixed_string(x + 9, iy + 2, label, fg);   /* the default action is bold */
    }
}

/* The help line of the item under the pointer in this window's open drop-down (for the status bar), or 0. */
const char *mb_hover_help(int owner, int wx, int wy, const mb_menu_t *menus, int n) {
    if (mb_owner != owner || mb_menu_open < 0 || mb_menu_open >= n) return 0;
    const mb_menu_t *m = &menus[mb_menu_open];
    int x = mb_title_x(menus, mb_menu_open, wx), y = wy + TITLEBAR_H + MB_H, w = mb_drop_w(m);
    for (int i = 0; i < m->n; i++)
        if (in_rect(mx, my, x + 1, mb_item_y(m, i, y), w - 2, MB_ITEM_H)) return m->item[i].help;
    return 0;
}

/* A left click at (px,py). Returns 1 if the menu machinery took it (the app should do nothing else with it):
 *   *item_out >= 0  an item was chosen: (*menu_out, *item_out)
 *   *item_out == -1 a menu title was clicked (opened/closed/switched) or the click was swallowed by the bar
 * Returns 0 if the click is not the menu's business -- after closing this window's open drop-down, if there was one. */
int mb_click(int owner, int wx, int wy, int ww, const mb_menu_t *menus, int n, int px, int py, int *menu_out, int *item_out) {
    *menu_out = -1; *item_out = -1;
    int bar_y = wy + TITLEBAR_H + 1;
    if (mb_owner == owner && mb_menu_open >= 0 && mb_menu_open < n) {              /* a drop-down is open: items first */
        const mb_menu_t *m = &menus[mb_menu_open];
        int x = mb_title_x(menus, mb_menu_open, wx), y = wy + TITLEBAR_H + MB_H, w = mb_drop_w(m);
        for (int i = 0; i < m->n; i++) {
            if (in_rect(px, py, x + 1, mb_item_y(m, i, y), w - 2, MB_ITEM_H)) {
                if (m->item[i].fl & MBF_OFF) return 1;                         /* a greyed item: swallowed, the menu stays open */
                *menu_out = mb_menu_open; *item_out = i;
                mb_close();
                return 1;
            }
        }
    }
    if (in_rect(px, py, wx + 1, bar_y, ww - 2, MB_H)) {                           /* the bar */
        for (int i = 0; i < n; i++) {
            if (in_rect(px, py, mb_title_x(menus, i, wx), bar_y, mb_title_w(&menus[i]), MB_H)) {
                if (mb_owner == owner && mb_menu_open == i) mb_close();
                else { mb_owner = owner; mb_menu_open = i; }
                return 1;
            }
        }
        return 1;                                                                  /* empty part of the bar: swallow */
    }
    if (mb_owner == owner) mb_close();                                             /* a click elsewhere dismisses the drop-down */
    return 0;
}

