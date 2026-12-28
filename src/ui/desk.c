/* SPDX-License-Identifier: GPL-3.0-only */
/* desk.c -- see desk.h. */
#include "ui/desk.h"
#include "apps/minifiles.h"
#include "apps/notepad/file_menu.h"
#include "apps/progwin.h"
#include "apps/terminal.h"
#include "apps/web/ctx.h"
#include "apps/installer.h"
#include "apps/notepad/save.h"
#include "ui/window.h"
#include "drivers/console/vga.h"
#include "fs/mwfs/fs.h"
#include "fs/vfs/vfs.h"
#include "gfx/font/font.h"
#include "kernel/syscall/mwp_meta.h"
#include "lib/lang/lang.h"
#include "lib/string/util.h"
#include "ui/clock.h"
#include "ui/ctxmenu_actions.h"
#include "ui/desktop_color.h"
#include "ui/icons.h"
#include "ui/widgets.h"
#include "ui/textfield.h"
#include "ui/theme.h"
#include "drivers/input/keyboard.h"

#define TARGET_MAX 80
#define DESK_EDIT_W 96

typedef struct { char file[40]; char target[TARGET_MAX]; u8 lnk; } item_t;
static item_t items[DESK_MAX];
static int count = 0;
static int editing = -1;                      /* the icon being renamed, else -1 */
static char edit_name[40];
static tf_t edit_tf;

/* the built-in apps, in the order their first shortcuts are made: the old places of their icons */
static const char *const apps[5] = { "NOTEPAD", "SETTING", "MINIWEB", "MINISHELL", "MINIFILES" };
static const u8 app_icon[5] = { ICONC_NOTEPAD, ICONC_SETTING, ICONC_WEB, ICONC_TERM, ICONC_FILES };

static void copy(char *d, const char *s, u32 cap) { u32 i = 0; while (s[i] && i + 1 < cap) { d[i] = s[i]; i++; } d[i] = 0; }
static void join(char *out, u32 cap, const char *dir, const char *name, const char *tail) {
    u32 l = 0; out[0] = 0;
    append_str(out, &l, cap, dir);
    if (l && out[l - 1] != '/') append_str(out, &l, cap, "/");
    append_str(out, &l, cap, name); append_str(out, &l, cap, tail);
}
static int ends_with(const char *s, const char *tail) {
    u32 n = 0, m = 0; while (s[n]) n++; while (tail[m]) m++;
    return n > m && mwfs_name_eq(s + n - m, tail);
}

/* "NOTEPAD", "notepad.mwp" or "/progs/NOTEPAD.MWP": which built-in app, else -1 */
static int app_of(const char *s) {
    if (s[0] == '/') { char p[8]; copy(p, s, sizeof p); if (!mwfs_name_eq(p, "/progs/")) return -1; s += 7; }
    char n[16]; copy(n, s, sizeof n);
    u32 k = 0; while (n[k]) k++;
    if (ends_with(n, ".MWP")) n[k - 4] = 0;
    for (int i = 0; i < 5; i++) if (mwfs_name_eq(n, apps[i])) return i;
    return -1;
}

int desk_open_app(const char *name) {
    int a = app_of(name);
    if (a < 0) return 0;
    if (a == 0) status = pm_new_notepad();
    else if (a == 1) { setting.open = 1; win_z_raise(WIN_ID_SETTING); status = t(STR_SETTING_OPENED); }
    else if (a == 2) { web_open_window(); status = t(STR_WEB_OPENED); }
    else if (a == 3) status = term_open_new();
    else { files_open_window(); status = t(STR_FILES_OPENED); }
    return 1;
}

/* writes a file in a folder, also where the folder belongs to the system (/progs, /usr at the first start) */
static int put_file(const char *path, const char *text) {
    u32 n = 0; while (text[n]) n++;
    return vfs_write(path, (const u8 *)text, n, 0);
}

static void first_start(void) {
    int was = vfs_priv; vfs_priv = 1;
    vfs_mkdir("/usr"); vfs_mkdir(DESK_DIR);
    for (int i = 0; i < 5; i++) {
        char p[64], t[40];
        join(t, sizeof t, "/progs", apps[i], ".MWP");
        vfs_node_t n;
        if (vfs_stat(t, &n) != MWFS_OK) put_file(t, "builtin\n");             /* the app is part of the kernel: this stands for it in /progs */
        join(p, sizeof p, DESK_DIR, apps[i], ".MWP.LNK");
        put_file(p, t);
    }
    vfs_priv = was;
}

void desk_rescan(void) {
    vfs_node_t d;
    if (vfs_stat(DESK_DIR, &d) != MWFS_OK) { first_start(); fs_rescan_progs(); if (vfs_stat(DESK_DIR, &d) != MWFS_OK) { count = 0; return; } }
    mwfs_vol_t *v = fs_root();
    mwfs_dirent_t e;
    count = 0; editing = -1;                                                  /* the icons may have moved */
    for (u32 i = 0; v && count < DESK_MAX && mwfs_dir_nth(v, d.ino, i, &e) == 1; i++) {
        item_t *it = &items[count++];
        copy(it->file, e.name, sizeof it->file);
        it->lnk = e.type == MWFS_T_FILE && ends_with(e.name, ".LNK");
        join(it->target, sizeof it->target, DESK_DIR, e.name, "");
        if (it->lnk) {
            u32 len = 0, k = 0; char text[TARGET_MAX];
            if (vfs_read(it->target, (u8 *)text, sizeof text - 1, &len, 0) != MWFS_OK) len = 0;
            while (k < len && text[k] != '\n' && text[k] != '\r') k++;
            text[k] = 0;
            copy(it->target, text, sizeof it->target);
        }
    }
}

int desk_count(void) { return count; }
int desk_is_lnk(int n) { return n >= 0 && n < count && items[n].lnk; }

void desk_open_target(const char *t) {
    if (!t[0] || desk_open_app(t)) return;
    vfs_node_t n;
    if (t[0] == '/' && vfs_stat(t, &n) == MWFS_OK) {
        if (n.type == MWFS_T_DIR) { files_show(t); return; }
        const char *leaf = n.leaf;
        if (ends_with(leaf, ".LNK")) {                                         /* one step only: a shortcut to a shortcut does not loop */
            char text[TARGET_MAX]; u32 len = 0, k = 0;
            if (vfs_read(t, (u8 *)text, sizeof text - 1, &len, 0) != MWFS_OK) return;
            while (k < len && text[k] != '\n' && text[k] != '\r') k++;
            text[k] = 0;
            if (!ends_with(text, ".LNK")) desk_open_target(text);
            return;
        }
        if (ends_with(leaf, ".MWP")) {
            int slot = prog_find_by_name(leaf);
            const char *why = slot >= 0 ? pw_launch(slot, prog_name_of(slot)) : "Programs run from /progs.";
            if (why) status = why;
            return;
        }
        int slot = fs_find_by_name(leaf);
        if (slot >= 0) { open_document_slot(slot); return; }
        status = "Only documents in /home/docs open in Notepad.";
        return;
    }
    int slot = prog_find_by_name(t);                                           /* a program by name, e.g. an mwpm package */
    if (slot >= 0) { const char *why = pw_launch(slot, prog_name_of(slot)); if (why) status = why; return; }
    const char *why = term_run_command(t);                                     /* anything else is a MiniShell command */
    if (why) status = why;
}

void desk_open(int n) {
    if (n >= 0 && n < count) desk_open_target(items[n].target);
}

/* an 11 x 11 arrow in the icon's lower left corner: black frame, white, blue arrow */
static void arrow(int x, int y) {
    static const char pic[11][12] = { "###########", "#wwwwwwwww#", "#wwbbbbbbw#", "#wwwbbbbbw#", "#wwwwbbbbw#", "#wwwbbbbbw#", "#wwbbbwbbw#", "#wbbbwwwbw#", "#wbbwwwwww#",
                                      "#wwwwwwwww#", "###########" };
    for (int r = 0; r < 11; r++) for (int c = 0; c < 11; c++)
        bb_fillrect(x + c, y + r, 1, 1, pic[r][c] == '#' ? 0x000000u : pic[r][c] == 'w' ? 0xFFFFFFu : 0x0099FFu);
}

/* the icon of what the item leads to */
static void glyph(int x, int y, const item_t *it) {
    const char *t = it->target;
    int a = app_of(t);
    if (a >= 0) { blit_icon32(x, y, app_icon[a]); return; }
    vfs_node_t n;
    int path = t[0] == '/' && vfs_stat(t, &n) == MWFS_OK;
    if (path && n.type == MWFS_T_DIR) { blit_icon32(x, y, ICONC_FILES); return; }
    const char *leaf = path ? n.leaf : t;
    int slot = (!path || ends_with(leaf, ".MWP")) ? prog_find_by_name(leaf) : -1;
    if (slot >= 0) { const u32 *own = mwp_icon32_of(slot); if (own) blit_rgba32(x, y, own); else blit_icon32(x, y, ICONC_PROG); return; }
    blit_icon32(x, y, path ? ICONC_DOC : ICONC_TERM);                           /* a file, or a command */
}

void desk_draw(void) {
    for (int k = 0; k < count; k++) {
        const item_t *it = &items[k];
        int x = DESK_CELL_X(k), y = DESK_CELL_Y(k), gx = x + (ICON_SLOT_W - ICON_GLYPH_W) / 2;
        char name[40], stem[10], ext[14];
        copy(name, it->file, sizeof name);
        u32 n = 0; while (name[n]) n++;
        int dot = -1; for (u32 i = 0; i < n; i++) if (name[i] == '.' && (dot < 0 || !it->lnk)) dot = (int)i;   /* a shortcut keeps ".MWP.LNK" whole */
        u32 sl = dot > 0 ? (u32)dot : n, s = 0, e = 0;          /* second line: ".MWP.LNK", ".MWP (2).LNK" */
        for (; s < sl && s < 9; s++) stem[s] = name[s];
        if (sl > 9) stem[8] = '~';
        stem[s] = 0;
        for (int i = dot; i > 0 && name[i] && e < 13; i++) ext[e++] = name[i];
        ext[e] = 0;
        glyph(gx, y, it);
        if (it->lnk) arrow(gx, y + ICON_GLYPH_H - 11);
        if (k == editing) {                                                     /* the name is being typed: a box over the label */
            ui_field(x - 8, y + ICON_GLYPH_H + 2, DESK_EDIT_W, FONT_CELL + 6, TH_FIELD, 1);
            tf_draw(&edit_tf, edit_name, TF_NAME, x - 5, y + ICON_GLYPH_H + 5, DESK_EDIT_W - 6, 0, 1, TH_FIELD_TEXT);
            continue;
        }
        font_draw_k(x + (ICON_SLOT_W - font_width_k(stem)) / 2, y + ICON_GLYPH_H + 4, stem, desktop_fg);
        if (e) font_draw_k(x + (ICON_SLOT_W - font_width_k(ext)) / 2, y + ICON_GLYPH_H + 4 + FONT_CELL + 1, ext, desktop_fg);
    }
}

int desk_make_shortcut(const char *dir, const char *name, const char *target) {
    char path[160], leaf[40], num[8];
    int was = vfs_priv; vfs_priv = 1;                                          /* a shortcut may be put next to what it points to, system folders too */
    int e = MWFS_E_EXIST;
    for (int i = 1; i < 10 && e == MWFS_E_EXIST; i++) {
        copy(leaf, name, 26);
        u32 l = 0; while (leaf[l]) l++;
        if (i > 1) { num[0] = ' '; num[1] = '('; num[2] = (char)('0' + i); num[3] = ')'; num[4] = 0; append_str(leaf, &l, sizeof leaf, num); }
        join(path, sizeof path, dir, leaf, ".LNK");
        vfs_node_t n;
        if (vfs_stat(path, &n) == MWFS_OK) continue;
        e = put_file(path, target);
    }
    vfs_priv = was;
    fx_resync_desktop();
    return e;
}

void desk_copy_shortcut(int n) {
    if (n < 0 || n >= count) return;
    char name[40]; copy(name, items[n].file, sizeof name);
    u32 l = 0; while (name[l]) l++;
    if (items[n].lnk) name[l - 4] = 0;
    char target[TARGET_MAX]; copy(target, items[n].target, sizeof target);
    if (desk_make_shortcut(DESK_DIR, name, target) != MWFS_OK) status = "The shortcut could not be created.";
}

void desk_delete(int n) {
    if (!desk_is_lnk(n)) return;
    char path[64]; join(path, sizeof path, DESK_DIR, items[n].file, "");
    int was = vfs_priv; vfs_priv = 1; vfs_rm(path); vfs_priv = was;
    fx_resync_desktop();
}

/* ---- Rename: a box under the icon (ui/textfield.h, so Hangul works). A shortcut keeps its ".LNK": only what is before it is edited. ---- */
int desk_editing(void) { return editing >= 0; }

void desk_rename(int n) {
    if (n < 0 || n >= count) return;
    copy(edit_name, items[n].file, sizeof edit_name);
    u32 l = 0; while (edit_name[l]) l++;
    if (items[n].lnk) edit_name[l - 4] = 0;
    editing = n;
    tf_select_all(&edit_tf, edit_name); edit_tf.scroll = 0;
}

static void commit(void) {
    int n = editing;
    editing = -1;
    if (n < 0 || n >= count) return;
    char leaf[48], from[96], to[96];
    u32 l = 0; leaf[0] = 0;
    append_str(leaf, &l, sizeof leaf, edit_name);
    if (items[n].lnk) append_str(leaf, &l, sizeof leaf, ".LNK");
    if (!edit_name[0] || !mwfs_name_ok(leaf)) { status = "That is not a valid name."; return; }
    join(from, sizeof from, DESK_DIR, items[n].file, ""); join(to, sizeof to, DESK_DIR, leaf, "");
    u32 i = 0; while (from[i] && from[i] == to[i]) i++;
    if (from[i] == to[i]) return;                                              /* unchanged */
    vfs_node_t nd;
    if (vfs_stat(to, &nd) == MWFS_OK && !mwfs_name_eq(leaf, items[n].file)) { status = "That name is already used."; return; }
    int was = vfs_priv; vfs_priv = 1;
    int e = vfs_mv(from, to);
    vfs_priv = was;
    if (e != MWFS_OK) { status = mwfs_err_text(e); return; }
    fx_resync_desktop();
}

void desk_key(int k) {
    if (editing < 0) return;
    if (k == '\n') { tf_ime_flush(); commit(); }
    else if (k == 27) { tf_ime_flush(); editing = -1; }
    else if (k != KEY_NONE) tf_key(&edit_tf, edit_name, 27, TF_NAME, k, 0);      /* 27 + ".LNK" fits a file name */
}

void desk_click(int mx, int my) {
    if (editing < 0) return;
    int x = DESK_CELL_X(editing) - 8, y = DESK_CELL_Y(editing) + ICON_GLYPH_H + 2;
    if (mx >= x && mx < x + DESK_EDIT_W && my >= y && my < y + FONT_CELL + 6) tf_mouse_down(&edit_tf, edit_name, TF_NAME, mx, keyboard_shift_held());
    else { tf_ime_flush(); commit(); }                                          /* a click elsewhere keeps the new name, as in MiniFiles */
}
