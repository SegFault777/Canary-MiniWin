/* SPDX-License-Identifier: GPL-3.0-only */
/* lnkwizard.c -- see lnkwizard.h. It runs as a program window (pw_launch_fn), like the Start menu's wizard. */
#include "apps/lnkwizard.h"
#include "apps/installer.h"
#include "apps/minifiles.h"
#include "ui/clock.h"
#include "apps/progwin.h"
#include "drivers/console/vga.h"
#include "drivers/input/hangul_ime.h"
#include "drivers/input/keyboard.h"
#include "fs/mwfs/fs.h"
#include "fs/vfs/vfs.h"
#include "gfx/font/font.h"
#include "lib/lang/lang.h"
#include "lib/string/util.h"
#include "ui/desk.h"
#include "ui/icon16.h"
#include "ui/textfield.h"
#include "ui/theme.h"
#include "ui/widgets.h"

#define LW_ROWS 48
#define ART_W   84

static char dir_[VFS_PATH_MAX], cmd[96], name[40], at[VFS_PATH_MAX], err[64];
static tf_t tf_cmd, tf_name;
static struct { char name[MWFS_NAME_MAX + 1]; u8 dir; } row[LW_ROWS];
static int nrow, sel, top, page, quit, was_down;

static int add_row(const mwfs_dirent_t *e, void *ctx) {
    (void)ctx;
    kstrcpy(row[nrow].name, e->name, sizeof row[0].name); row[nrow].dir = e->type == MWFS_T_DIR;
    return ++nrow < LW_ROWS;
}
static void list(void) {
    vfs_node_t d;
    nrow = 0; sel = top = 0;
    if (at[1]) { kstrcpy(row[0].name, "..", sizeof row[0].name); row[0].dir = 1; nrow = 1; }
    if (vfs_stat(at, &d) == MWFS_OK) vfs_ls_each(&d, add_row, 0);
}
/* the chosen row: into a folder (0), or its path into the command line (1) */
static int take(int into) {
    if (sel >= nrow) return 0;
    if (row[sel].dir && row[sel].name[0] == '.' && row[sel].name[1] == '.' && !row[sel].name[2]) {
        int l = 0; while (at[l]) l++;
        while (l > 1 && at[l - 1] != '/') l--;
        at[l > 1 ? l - 1 : 1] = 0; list(); return 0;
    }
    char p[VFS_PATH_MAX]; u32 l = 0;
    append_str(p, &l, sizeof p, at); if (at[1]) append_str(p, &l, sizeof p, "/"); append_str(p, &l, sizeof p, row[sel].name);
    if (row[sel].dir && into) { kstrcpy(at, p, sizeof at); list(); return 0; }
    kstrcpy(cmd, p, sizeof cmd); tf_select_all(&tf_cmd, cmd); tf_cmd.anchor = tf_cmd.caret;
    return 1;
}

/* the picture at the left, drawn from MiniWin's own icons: a file and a program, an arrow, and the desktop they land on */
static void art(int h) {
    bb_fillrect(8, 8, ART_W, h, 0x008080u);
    ic16_blit(22, 20, IC_DOC); ic16_blit(56, 20, IC_PROG);
    for (int i = 0; i < 24; i++) bb_fillrect(49, 44 + i, 3, 1, 0xFFFFFFu);
    for (int i = 0; i < 7; i++) bb_fillrect(44 + i, 68 + i, 13 - 2 * i, 1, 0xFFFFFFu);
    bb_fillrect(18, 84, 64, 44, TH_FACE); bb_rect(18, 84, 64, 44, TH_OUTLINE);
    bb_fillrect(21, 87, 58, 32, 0x55FFFFu);
    ic16_blit(26, 92, IC_FOLDER); bb_fillrect(24, 110, 20, 2, 0x000000u);
    bb_fillrect(21, 121, 58, 5, TH_SHADOW);
}

static void finish(void) {
    if (!name[0]) { kstrcpy(err, "Type a name.", sizeof err); return; }
    int e = desk_make_shortcut(dir_, name, cmd);
    if (e != MWFS_OK) { kstrcpy(err, mwfs_err_text(e), sizeof err); return; }
    fx_resync_desktop(); fx_refresh_all();
    quit = 1;
}
/* step 1 -> 2: the command must mean something; the name is suggested from it */
static void next(void) {
    vfs_node_t n;
    err[0] = 0;
    if (!cmd[0]) return;
    if (cmd[0] == '/' && vfs_stat(cmd, &n) != MWFS_OK) { kstrcpy(err, "That file cannot be found.", sizeof err); return; }
    const char *l = cmd;
    if (cmd[0] == '/') { for (const char *p = cmd; *p; p++) if (*p == '/' && p[1]) l = p + 1; }
    u32 k = 0;
    while (l[k] && l[k] != ' ' && l[k] != '/' && k < MWFS_NAME_MAX - 8) { name[k] = l[k]; k++; }
    name[k] = 0;
    tf_select_all(&tf_name, name); tf_name.scroll = 0;
    page = 1;
}

static void main_(void) {
    cmd[0] = name[0] = err[0] = 0; page = quit = was_down = 0;
    kstrcpy(at, "/", sizeof at);
    tf_select_all(&tf_cmd, cmd); tf_cmd.scroll = 0;
    while (!quit) {
        int mx = pw.mx, my = pw.my, down = pw.mb & 1, click = down && !was_down; was_down = down;
        int k = pw_pop_key(), cw = pw_cw(), ch = pw_ch(), by = ch - 28;
        bb_fillrect(0, 0, cw, ch, TH_FACE);
        if (page == 2) {                                                        /* Browse */
            font_draw_k(10, 8, at, TH_TEXT);
            int y = 28, rh = 16, vis = (ch - y - 40) / rh; if (vis < 1) vis = 1;
            ui_field(10, y, cw - 20, vis * rh + 4, TH_FIELD, 1);
            if (k == KEY_DOWN && sel < nrow - 1) sel++; else if (k == KEY_UP && sel > 0) sel--;
            if (sel < top) top = sel;
            if (sel >= top + vis) top = sel - vis + 1;
            int again = 0;
            if (click && in_rect(mx, my, 12, y + 2, cw - 24, vis * rh)) { int i = top + (my - y - 2) / rh; if (i < nrow) { again = i == sel; sel = i; } }
            for (int i = 0; i < vis && top + i < nrow; i++) {
                int ry = y + 2 + i * rh, on = top + i == sel;
                if (on) bb_fillrect(12, ry, cw - 24, rh, TH_ACCENT);
                ic16_blit(16, ry, row[top + i].dir ? IC_FOLDER : IC_DOC);
                font_draw_k(38, ry + 2, row[top + i].name, on ? TH_TEXT_INVERSE : TH_TEXT);
            }
            if (again || k == '\n') { if (take(1)) page = 0; }                   /* a second click on a row opens it */
            if (ins_button(cw - 180, by, 80, 20, SKO("OK", "확인"), nrow > 0, mx, my, down, click)) { if (take(0)) page = 0; }
            if (ins_button(cw - 90, by, 80, 20, SKO("Cancel", "취소"), 1, mx, my, down, click) || k == 27) page = 0;
        } else {
            art(by - 16);
            int x = ART_W + 18, w = cw - x - 10;
            int y = ins_wrap(x, 10, w, page ? SKO("Select a name for the shortcut:", "바로 가기의 이름을 정하세요:")
                             : SKO("Type the location and name of the item you want a shortcut to. Or click Browse.", "바로 가기를 만들 항목의 위치와 이름을 입력하거나 찾아보기를 누르세요."), TH_TEXT) + 10;
            if (!page) { font_draw_k(x, y, SKO("Command line:", "명령줄:"), TH_TEXT); y += 16; }
            char *buf = page ? name : cmd;
            tf_t *tf = page ? &tf_name : &tf_cmd;
            int fl = page ? TF_NAME : TF_ASCII;
            u32 cap = page ? sizeof name - 4 : sizeof cmd;
            if (k > 0 && k != '\n' && k != 27) { tf_key(tf, buf, cap, fl, k, 0); err[0] = 0; }
            if (click && in_rect(mx, my, x, y, w, 20)) tf_mouse_down(tf, buf, fl, mx, 0);
            ui_field(x, y, w, 20, TH_FIELD, 1);
            tf_draw(tf, buf, fl, x + 4, y + 4, w - 8, 0, 1, TH_FIELD_TEXT);
            y += 28;
            if (!page && ins_button(x, y, 90, 20, SKO("Browse...", "찾아보기..."), 1, mx, my, down, click)) { tf_ime_flush(); list(); page = 2; }
            if (err[0]) ins_wrap(x, y + 28, w, err, COL_RED);
            ui_hline(8, by - 6, cw - 16, TH_SHADOW); ui_hline(8, by - 5, cw - 16, TH_LIGHT);
            if (ins_button(cw - 270, by, 80, 20, SKO("< Back", "< 뒤로"), page == 1, mx, my, down, click)) { tf_ime_flush(); page = 0; err[0] = 0; }
            if (ins_button(cw - 180, by, 80, 20, page == 1 ? SKO("Finish", "마침") : SKO("Next >", "다음 >"), buf[0] != 0, mx, my, down, click) || k == '\n') {
                tf_ime_flush();
                if (page == 1) finish(); else if (page == 0) next();
            }
            if (ins_button(cw - 90, by, 80, 20, SKO("Cancel", "취소"), 1, mx, my, down, click) || k == 27) quit = 1;
        }
        pw_yield();
    }
}

const char *lnkwizard_open(const char *dir) {
    kstrcpy(dir_, dir, sizeof dir_);
    return pw_launch_fn(main_, "CREATE SHORTCUT", IC_PROG);
}
