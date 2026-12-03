/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_WEB_VIEW_H
#define MW_APPS_WEB_VIEW_H
#include "apps/notepad/windows.h"
#include "kernel/types.h"
#include "ui/menubar.h"

/* apps/web/view.h -- MINIWEB.MWP drawing: window chrome, address bar, page body, scrolling, clicks, form submit.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* Where the page body (text area + scrollbar) sits inside the window. One function so drawing,
 * scrolling and click hit-testing can never disagree about the geometry. */
void web_body_geom(int *bx, int *by, int *bw, int *bh);
#define WEB_LINE_H FONT_LINE_H             /* the failure screens still draw plain text lines */
#define WEB_SCROLL_STEP (3 * 14)                /* one arrow-key press: three body-text lines, in pixels */
int web_view_h(void);
void web_scroll_by(int px);

void web_ime_flush(void);

/* One key for the focused page field. Returns what rd_ctl_key() returns: 0 nothing, 1 the text changed, 2 Enter (submit). */
int web_ctl_key(int k);

/* Draws the rendered page into the window body (the engine clips to it), then the scrollbar. */

/* ---------------------------------------------------------------- MiniWeb's menu bar: the page, the sites, help */
#define WEB_MENU_N 5
extern const mb_menu_t web_menus[WEB_MENU_N];

void web_menu_action(int menu, int item);

/* ---------------------------------------------------------------- the toolbar */
typedef struct { const char *icon, *en, *ko; } web_tb_def_s;

int web_tb_enabled(int i);
void web_tb_fire(int i);

/* ---------------------------------------------------------------- the About box (MiniWin's own words) */
#define WEB_ABOUT_W 330
#define WEB_ABOUT_H 128
static inline int web_about_x(void) { return dlg_ox(DLG_WEB); }        /* the About box is a window of its own now (ui/dialog.h); its contents start at its corner */
static inline int web_about_y(void) { return dlg_oy(DLG_WEB); }
static inline int web_about_ok_x(void) { return web_about_x() + (WEB_ABOUT_W - 70) / 2; }
static inline int web_about_ok_y(void) { return web_about_y() + WEB_ABOUT_H - 30; }
int web_about_ok_hit(int mx, int my);
void web_draw_about(void);

/* A form was submitted (a button clicked, or Enter pressed in a text field): build the query string and
 * GET (or POST) the form's action. */
#define WEB_QUERY_MAX 480
void web_submit_form(u32 form, u32 submitter);

/* A mouse click somewhere in the page area: on the scrollbar it scrolls; on the page it follows a link,
 * pokes a form control, or opens/closes a <details>. Returns 1 if the click landed in the body region at all
 * (so the caller doesn't treat it as a click on nothing). */
/* The href of the link under (mx,my) on the shown page (for the right-click menu); 0 = no link there. */
int web_link_at(int mx, int my, char *href, u32 cap);

int web_page_click(int mx, int my);

void draw_web_window(void);

#endif
