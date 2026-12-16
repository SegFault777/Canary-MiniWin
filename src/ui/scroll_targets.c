/* SPDX-License-Identifier: GPL-3.0-only */
/* scroll_targets.c -- the definitions of ui/scroll_targets.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/scroll_targets.h"
#include "apps/minifiles.h"
#include "apps/notepad/file_menu.h"
#include "apps/notepad/save.h"
#include "apps/notepad/windows.h"
#include "apps/setting.h"
#include "apps/terminal.h"
#include "apps/web/state.h"
#include "apps/web/view.h"
#include "gfx/font/font.h"
#include "ui/scrollbar.h"
#include "ui/theme.h"
#include "ui/window.h"

/* ---- MiniWeb: pixels ---- */
static int sbt_web_geom(int *x, int *y, int *h, int *total, int *page, int *pos) {
    if (!web_win.open || web_win.minimized) return 0;
    int bx, by, bw, bh;
    web_body_geom(&bx, &by, &bw, &bh);
    *x = bx + bw; *y = by; *h = bh;
    *total = web_doc_h > 0 ? web_doc_h : 1; *page = bh; *pos = web_scroll_px;
    return 1;
}

static void sbt_web_set(int p) { web_scroll_px = p; }

/* ---- MiniShell: rows. The terminal counts its scroll back from the NEWEST line, a scroll bar from the top: converted here ---- */
static int sbt_term_total(void) { int r = term_visible_rows(); return term_scroll_count > r ? term_scroll_count : r; }

static int sbt_term_geom(int *x, int *y, int *h, int *total, int *page, int *pos) {
    if (!term_win.open || term_win.minimized) return 0;
    *x = term_win.x + term_win.w - 3 - SB_W; *y = term_output_y(); *h = term_output_h();
    *total = sbt_term_total(); *page = term_visible_rows(); *pos = *total - *page - term_scroll_off;
    return 1;
}

static void sbt_term_set(int p) { term_scroll_off = sbt_term_total() - term_visible_rows() - p; }

/* MiniShell's horizontal bar (alpha-12): columns. Shown only when a stored line is wider than the window (term_hbar_shown). */
static int sbt_term_hgeom(int *x, int *y, int *h, int *total, int *page, int *pos) {
    if (!term_win.open || term_win.minimized || !term_hbar_shown()) return 0;
    *x = term_win.x + 2; *y = term_hbar_y(); *h = term_win.w - 5 - SB_W;
    *total = term_max_len(); *page = term_vis_cols(); *pos = term_hscroll;
    return 1;
}

static void sbt_term_hset(int p) { term_hscroll = p; }

/* One set of callbacks per MiniShell window (the scroll-bar callbacks are not told which window they are for): each one looks at its own shell for the moment. */
#define SBT_TERM(n) \
static int  sbt_term##n##_geom(int *x, int *y, int *h, int *total, int *page, int *pos) { int k = term_push(WIN_ID_TERMINAL + n); int r = sbt_term_geom(x, y, h, total, page, pos); term_pop(k); return r; } \
static void sbt_term##n##_set(int p)                                                    { int k = term_push(WIN_ID_TERMINAL + n); sbt_term_set(p); term_pop(k); } \
static int  sbt_term##n##_hgeom(int *x, int *y, int *h, int *total, int *page, int *pos) { int k = term_push(WIN_ID_TERMINAL + n); int r = sbt_term_hgeom(x, y, h, total, page, pos); term_pop(k); return r; } \
static void sbt_term##n##_hset(int p)                                                   { int k = term_push(WIN_ID_TERMINAL + n); sbt_term_hset(p); term_pop(k); }
SBT_TERM(0) SBT_TERM(1) SBT_TERM(2) SBT_TERM(3)
_Static_assert(TERM_MAX == 4, "scroll_targets.c has callbacks for four MiniShell windows");

/* ---- Settings (the Control Panel, alpha-13): the icon grid scrolls by rows; an open page scrolls by lines and by columns ---- */
static int sbt_set_geom(int *x, int *y, int *h, int *total, int *page, int *pos) {
    if (!setting.open || setting.minimized) return 0;
    if (setting_page < 0) {
        cp_grid_t g; cp_grid(&g);
        if (!g.vbar) return 0;
        *x = g.fx + g.fw - 2 - SB_W; *y = g.fy + 2; *h = g.fh - 4;
        *total = g.rows; *page = g.vis; *pos = setting_gscroll;
        return 1;
    }
    setting_view_t v; setting_view(&v);
    if (!v.vbar) return 0;
    *x = setting.x + setting.w - 3 - SB_W; *y = v.y; *h = v.h;
    *total = v.n; *page = v.rows; *pos = setting_scroll;
    return 1;
}

static void sbt_set_set(int p) { if (setting_page < 0) setting_gscroll = p; else setting_scroll = p; }

static int sbt_set_hgeom(int *x, int *y, int *h, int *total, int *page, int *pos) {
    if (!setting.open || setting.minimized || setting_page < 0) return 0;
    setting_view_t v; setting_view(&v);
    if (!v.hbar) return 0;
    *x = v.x; *y = setting_status_y() - 3 - SB_W; *h = v.w;
    *total = v.maxc; *page = v.cols; *pos = setting_hscroll;
    return 1;
}

static void sbt_set_hset(int p) { setting_hscroll = p; }

/* ---- MiniFiles: rows ---- */
static int sbt_files_geom(int *x, int *y, int *h, int *total, int *page, int *pos) {
    if (!files_win.open || files_win.minimized || files_row_count <= files_visible_rows()) return 0;
    *x = files_list_x() + files_list_w() - SB_W - 1; *y = files_list_y() + 1; *h = files_list_h() - 2;
    *total = files_row_count; *page = files_visible_rows(); *pos = files_scroll;
    return 1;
}

static void sbt_files_set(int p) { files_scroll = p; }

/* MiniFiles' folder tree: a second bar in the same window, registered under its own owner id (SB_OWNER_FILES_TREE). */
static int sbt_ftree_geom(int *x, int *y, int *h, int *total, int *page, int *pos) {
    if (!files_win.open || files_win.minimized || fx_view_disks || fx_tree_n <= fx_tree_vis()) return 0;
    *x = fx_tree_x() + fx_tree_w() - SB_W - 1; *y = fx_tl_y() + 1; *h = fx_tl_h() - 2;
    *total = fx_tree_n; *page = fx_tree_vis(); *pos = fx_tscroll;
    return 1;
}

static void sbt_ftree_set(int p) { fx_tscroll = p; }

/* One set of callbacks per MiniFiles window: the callbacks do not know their window, so each one selects it for the moment (files_push) and gives the active one back. */
#define SBT_FILES(n)                                                                                                         \
static int  sbt_files##n##_geom(int *x, int *y, int *h, int *total, int *page, int *pos) { int k = files_push(WIN_ID_FILES + n); int r = sbt_files_geom(x, y, h, total, page, pos); files_pop(k); return r; } \
static void sbt_files##n##_set(int p)                                                    { int k = files_push(WIN_ID_FILES + n); sbt_files_set(p); files_pop(k); }                                \
static int  sbt_ftree##n##_geom(int *x, int *y, int *h, int *total, int *page, int *pos) { int k = files_push(WIN_ID_FILES + n); int r = sbt_ftree_geom(x, y, h, total, page, pos); files_pop(k); return r; } \
static void sbt_ftree##n##_set(int p)                                                    { int k = files_push(WIN_ID_FILES + n); sbt_ftree_set(p); files_pop(k); }
SBT_FILES(0) SBT_FILES(1) SBT_FILES(2) SBT_FILES(3)
typedef char sbt_assert_four_files[FILES_MAX == 4 ? 1 : -1];

#define SBT_NP(n)                                                                                                        \
static int sbt_np##n##_geom(int *x, int *y, int *h, int *total, int *page, int *pos) {                                  \
    notepad_t *np = &notepads[n];                                                                                        \
    if (!np->win.open || np->win.minimized || np->confirm_mode != CONFIRM_NONE) return 0;                                \
    *x = np->win.x + np->win.w - 5 - SB_W; *y = np->win.y + TITLEBAR_H + FONT_CELL + 6;                                  \
    *h = np->win.h - TITLEBAR_H - FONT_CELL - 10;                                                                        \
    *total = np_rows(np, np->win.w - 10); *page = np_visible_rows(np->win.h - TITLEBAR_H - FONT_CELL - 10); *pos = np->scroll; \
    return 1;                                                                                                            \
}                                                                                                                        \
static void sbt_np##n##_set(int p) { notepads[n].scroll = p; }

SBT_NP(0) SBT_NP(1) SBT_NP(2) SBT_NP(3)
typedef char sbt_assert_four_notepads[NOTEPAD_MAX == 4 ? 1 : -1];

void sb_register_all(void) {
    for (int w = 0; w < WEB_MAX; w++) sb_register(WIN_ID_WEB + w, sbt_web_geom, sbt_web_set, 14);        /* a line of body text, in pixels (the callbacks work on the owner of the web engine, which is the window whose bar is used) */
    sb_register(WIN_ID_TERMINAL + 0, sbt_term0_geom, sbt_term0_set, 1);  sb_register_h(WIN_ID_TERMINAL + 0, sbt_term0_hgeom, sbt_term0_hset, 2);
    sb_register(WIN_ID_TERMINAL + 1, sbt_term1_geom, sbt_term1_set, 1);  sb_register_h(WIN_ID_TERMINAL + 1, sbt_term1_hgeom, sbt_term1_hset, 2);
    sb_register(WIN_ID_TERMINAL + 2, sbt_term2_geom, sbt_term2_set, 1);  sb_register_h(WIN_ID_TERMINAL + 2, sbt_term2_hgeom, sbt_term2_hset, 2);
    sb_register(WIN_ID_TERMINAL + 3, sbt_term3_geom, sbt_term3_set, 1);  sb_register_h(WIN_ID_TERMINAL + 3, sbt_term3_hgeom, sbt_term3_hset, 2);
    sb_register(WIN_ID_SETTING, sbt_set_geom, sbt_set_set, 1);
    sb_register_h(WIN_ID_SETTING, sbt_set_hgeom, sbt_set_hset, 1);
    sb_register(WIN_ID_FILES + 0, sbt_files0_geom, sbt_files0_set, 1);  sb_register(SB_OWNER_FILES_TREE + 0, sbt_ftree0_geom, sbt_ftree0_set, 1);
    sb_register(WIN_ID_FILES + 1, sbt_files1_geom, sbt_files1_set, 1);  sb_register(SB_OWNER_FILES_TREE + 1, sbt_ftree1_geom, sbt_ftree1_set, 1);
    sb_register(WIN_ID_FILES + 2, sbt_files2_geom, sbt_files2_set, 1);  sb_register(SB_OWNER_FILES_TREE + 2, sbt_ftree2_geom, sbt_ftree2_set, 1);
    sb_register(WIN_ID_FILES + 3, sbt_files3_geom, sbt_files3_set, 1);  sb_register(SB_OWNER_FILES_TREE + 3, sbt_ftree3_geom, sbt_ftree3_set, 1);
    sb_register(0, sbt_np0_geom, sbt_np0_set, 1);
    sb_register(1, sbt_np1_geom, sbt_np1_set, 1);
    sb_register(2, sbt_np2_geom, sbt_np2_set, 1);
    sb_register(3, sbt_np3_geom, sbt_np3_set, 1);
}

