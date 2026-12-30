/* SPDX-License-Identifier: GPL-3.0-only */
/* openwith.c -- see openwith.h. */
#include "apps/openwith.h"
#include "apps/installer.h"                 /* ins_button(), ins_wrap() */
#include "apps/minifiles.h"
#include "apps/notepad/file_menu.h"
#include "ui/clock.h"
#include "apps/notepad/save.h"
#include "apps/notepad/windows.h"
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
#include "ui/menubar.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "ui/window.h"

#define OW_CFG     "/etc/OPENWITH.cfg"
#define OW_CFG_MAX 1024
#define OW_APPS    (1 + PROG_MAX_SLOTS)
#define OW_SHOWN   6                        /* apps in the submenu; the window lists all */

static char path_[VFS_PATH_MAX];             /* the file the menu or the window is about */
static char apps[OW_APPS][PROG_NAME_MAXLEN + 1];
static int napps;
static pm_item_t menu[OW_SHOWN + 2];

static int low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int same(const char *a, const char *b) { while (*a && low(*a) == low(*b)) { a++; b++; } return !*a && !*b; }
static const char *leaf_of(const char *p) { const char *l = p; for (; *p; p++) if (*p == '/') l = p + 1; return l; }
static const char *ext_of(const char *p) { const char *l = leaf_of(p), *e = ""; for (int i = 0; l[i]; i++) if (l[i] == '.' && i) e = l + i + 1; return e; }

int openwith_applies(const char *path) {
    vfs_node_t n;
    if (vfs_stat(path, &n) != MWFS_OK || n.type != MWFS_T_FILE) return 0;
    return 1;                                                          /* any file: a program or a shortcut can be looked into too */
}
/* programs and shortcuts always run by a double click: no remembered app for them */
static int remembers(const char *ext) { return ext[0] && !same(ext, "mwp") && !same(ext, "lnk"); }

static void scan_apps(void) {
    napps = 0;
    kstrcpy(apps[napps++], "NOTEPAD", sizeof apps[0]);
    for (int i = 0; i < PROG_MAX_SLOTS; i++)
        if (prog_tab[i].used && !desk_is_app(prog_names[i])) kstrcpy(apps[napps++], prog_names[i], sizeof apps[0]);
}

static const char *label_of(int k) { return k == 0 ? "NOTEPAD.mwp" : apps[k]; }
static int icon_of(int k) {
    if (k == 0) return IC_NOTEPAD;
    int s = prog_find_by_name(apps[k]);
    return s >= 0 && ic16_ready(IC_CUSTOM_BASE + s) ? IC_CUSTOM_BASE + s : IC_PROG;
}

/* a file of /home/docs is Notepad's own; any other file is read into an untitled window, so that Save makes a copy and leaves it alone */
static const char *in_notepad(const char *path) {
    int slot = fs_find_by_name(leaf_of(path));
    vfs_node_t a, b;
    if (slot >= 0 && vfs_stat(path, &a) == MWFS_OK) {
        char doc[VFS_PATH_MAX]; u32 l = 0;
        append_str(doc, &l, sizeof doc, "/home/docs/"); append_str(doc, &l, sizeof doc, leaf_of(path));
        if (vfs_stat(doc, &b) == MWFS_OK && a.vol == b.vol && a.ino == b.ino) return open_document_slot(slot) ? 0 : "Notepad could not open it.";
    }
    int w = find_free_notepad_slot();
    if (w < 0) return t(STR_ALL_NOTEPAD_WINDOWS_OPEN);
    /* any file opens: as much as a document holds, with what is not text shown as blanks */
    u32 cap = sizeof notepads[w].text_buf - 1, len;
    mwfs_ino_t ino;
    if (vfs_stat(path, &a) != MWFS_OK || !mwfs_ino_get(&vfs_vols[a.vol], a.ino, &ino)) return "The file cannot be read.";
    len = ino.size < cap ? ino.size : cap;
    if (len && mwfs_pread(&vfs_vols[a.vol], &ino, 0, (u8 *)notepads[w].text_buf, len) != (int)len) return "The file cannot be read.";
    for (u32 i = 0; i < len; i++) { u8 c = (u8)notepads[w].text_buf[i]; if (c < 32 && c != '\n' && c != '\t' && c != '\r') notepads[w].text_buf[i] = ' '; }
    int cut = ino.size > cap;
    active_np = &notepads[w];
    active_np->text_buf[len] = 0;
    active_np->text_len = len; active_np->caret = active_np->anchor = len;
    active_np->bound_slot = -1; active_np->file_menu_open = 0; active_np->confirm_mode = CONFIRM_NONE;
    active_np->win.open = 1; active_np->win.minimized = 0;
    ko_ime_reset();
    win_z_raise(w);
    status = cut ? "Opened the first 4 KB as a copy: Save puts it in /home/docs." : "Opened a copy: Save puts it in /home/docs.";
    return 0;
}

const char *openwith_run(const char *path, const char *app) {
    if (same(app, "NOTEPAD")) return in_notepad(path);
    int s = prog_find_by_name(app);
    return s < 0 ? "That program is not installed." : pw_launch_args(s, app, path);
}

/* ---- the remembered choice ---- */
static char cfg[OW_CFG_MAX];
static u32 cfg_len;
static void cfg_load(void) {
    cfg_len = 0;
    int was = vfs_priv; vfs_priv = 1;
    if (vfs_read(OW_CFG, (u8 *)cfg, OW_CFG_MAX - 1, &cfg_len, 0) != MWFS_OK) cfg_len = 0;
    vfs_priv = was; cfg[cfg_len] = 0;
}
/* the line of `ext`: its start or -1; *end is past its newline */
static int cfg_find(const char *ext, u32 *end) {
    u32 i = 0;
    while (i < cfg_len) {
        u32 s = i, k = 0;
        while (i < cfg_len && cfg[i] != '\n') i++;
        if (i < cfg_len) i++;
        while (ext[k] && low(cfg[s + k]) == low(ext[k])) k++;
        if (!ext[k] && cfg[s + k] == ' ') { *end = i; return (int)s; }
    }
    return -1;
}
static void cfg_set(const char *ext, const char *app) {
    if (!ext[0]) return;
    cfg_load();
    u32 end; int s = cfg_find(ext, &end);
    if (s >= 0) { for (u32 i = end; i <= cfg_len; i++) cfg[s + i - end] = cfg[i]; cfg_len -= end - (u32)s; }
    append_str(cfg, &cfg_len, OW_CFG_MAX, ext); append_str(cfg, &cfg_len, OW_CFG_MAX, " ");
    append_str(cfg, &cfg_len, OW_CFG_MAX, app); append_str(cfg, &cfg_len, OW_CFG_MAX, "\n");
    int was = vfs_priv; vfs_priv = 1; vfs_write(OW_CFG, (const u8 *)cfg, cfg_len, 0); vfs_priv = was;
}

int openwith_default(const char *path) {
    const char *ext = ext_of(path);
    if (!remembers(ext) || !openwith_applies(path)) return 0;
    cfg_load();
    u32 end; int s = cfg_find(ext, &end);
    if (s < 0) return 0;
    char app[PROG_NAME_MAXLEN + 1]; int k = 0;
    u32 i = (u32)s; while (cfg[i] != ' ') i++;
    for (i++; i < cfg_len && cfg[i] != '\n' && k < PROG_NAME_MAXLEN; i++) app[k++] = cfg[i];
    app[k] = 0;
    if (!same(app, "NOTEPAD") && prog_find_by_name(app) < 0) return 0;          /* it was removed: fall back to the usual way */
    const char *why = openwith_run(path, app);
    files_set_msg(why ? why : "Opened.");
    return 1;
}

/* ---- the submenu ---- */
const pm_item_t *openwith_menu(const char *path, int *n) {
    kstrcpy(path_, path, sizeof path_);
    scan_apps();
    int k = 0;
    for (; k < napps && k < OW_SHOWN; k++)
        menu[k] = (pm_item_t){ label_of(k), label_of(k), 0, OW_ID + k, "Opens the file with this app.", 0, 0, icon_of(k) + 1 };
    menu[k++] = (pm_item_t){ "Search with mwpm", "mwpm에서 검색", MBF_SEP, OW_SEARCH, "Types `mwpm search` in MiniShell: add what to look for.", 0, 0, IC_SEARCH + 1 };
    menu[k++] = (pm_item_t){ "Choose another app...", "다른 앱 선택...", 0, OW_CHOOSE, "Lists every app, and can remember the choice.", 0, 0, 0 };
    *n = k;
    return menu;
}

/* ---- "Choose another app..." ---- */
static int sel, top, keep, quit, was_down;
static void choose_main(void) {
    sel = top = keep = quit = was_down = 0;
    while (!quit) {
        int mx = pw.mx, my = pw.my, down = pw.mb & 1, click = down && !was_down; was_down = down;
        int k = pw_pop_key(), cw = pw_cw(), ch = pw_ch(), go = 0;
        bb_fillrect(0, 0, cw, ch, TH_FACE);
        char head[96]; u32 l = 0;
        append_str(head, &l, sizeof head, SKO("Open with which app: ", "어떤 앱으로 열까요: ")); append_str(head, &l, sizeof head, leaf_of(path_));
        int y = ins_wrap(10, 8, cw - 20, head, TH_TEXT) + 6;
        int rh = 18, vis = (ch - y - 60) / rh; if (vis < 1) vis = 1;
        ui_field(10, y, cw - 20, vis * rh + 4, TH_FIELD, 1);
        if (k == KEY_DOWN && sel < napps - 1) sel++; else if (k == KEY_UP && sel > 0) sel--;
        if (sel < top) top = sel;
        if (sel >= top + vis) top = sel - vis + 1;
        if (click && in_rect(mx, my, 12, y + 2, cw - 24, vis * rh)) { int i = top + (my - y - 2) / rh; if (i < napps) sel = i; }
        for (int i = 0; i < vis && top + i < napps; i++) {
            int ry = y + 2 + i * rh, on = top + i == sel;
            if (on) bb_fillrect(12, ry, cw - 24, rh, TH_ACCENT);
            ic16_blit(16, ry + 1, icon_of(top + i));
            font_draw_k(38, ry + 3, label_of(top + i), on ? TH_TEXT_INVERSE : TH_TEXT);
        }
        int by = y + vis * rh + 12;
        if (remembers(ext_of(path_))) {
            ui_field(10, by, 13, 13, TH_FIELD, 1);
            if (keep) font_draw_k(13, by, "x", TH_FIELD_TEXT);
            font_draw_k(30, by, SKO("Always use it for this kind of file", "이 종류의 파일에 항상 사용"), TH_TEXT);
            if (click && in_rect(mx, my, 10, by, cw - 20, 14)) keep = !keep;
        }
        if (ins_button(cw - 180, ch - 28, 80, 20, SKO("OK", "확인"), 1, mx, my, down, click) || k == '\n') go = 1;
        if (ins_button(cw - 90, ch - 28, 80, 20, SKO("Cancel", "취소"), 1, mx, my, down, click) || k == 27) quit = 1;
        if (go) {
            if (keep) cfg_set(ext_of(path_), apps[sel]);
            const char *why = openwith_run(path_, apps[sel]);
            if (why) status = why;
            quit = 1;
        }
        pw_yield();
    }
}

void openwith_menu_run(int id) {
    if (id == OW_SEARCH) { fx_type_into_shell("mwpm search ", ""); return; }
    if (id == OW_CHOOSE) { const char *why = pw_launch_fn(choose_main, "OPEN WITH", IC_PROG); if (why) status = why; return; }
    int k = id - OW_ID;
    if (k < 0 || k >= napps) return;
    const char *why = openwith_run(path_, apps[k]);
    files_set_msg(why ? why : "Opened.");
}
