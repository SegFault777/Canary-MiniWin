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
#include "fs/vfs/trash.h"
#include "drivers/storage/live.h"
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
#define DESK_EDIT_W 132                        /* room for a whole name: "SETTING.mwp.lnk" */
#define POS_FILE "/etc/DESKTOP.pos"             /* "name\tcolumn\trow" per icon, written when an icon is first dragged */
#define POS_MAX 2048
#define GRID_C 8
#define GRID_R 16
#define TRASH_KEY "*trash"                      /* not a file name: the Trash Can's line in POS_FILE */

typedef struct { char file[40]; char target[TARGET_MAX]; u8 lnk, trash, col, row; } item_t;
static item_t items[DESK_MAX];
static int count = 0;
static int editing = -1;                      /* the icon being renamed, else -1 */
static char edit_name[40];
static tf_t edit_tf;
static int drag = -1, dragging = 0, press_x, press_y, grab_x, grab_y;
#define DRAG_FILE (-2)                          /* dragging something of a MiniFiles window */
static char drag_path[VFS_PATH_MAX];
static int laid_w = 0, laid_h = 0;
static char pos_buf[POS_MAX];
static u32 pos_len = 0;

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

/* "NOTEPAD", "notepad.mwp" or "/progs/NOTEPAD.mwp": which built-in app, else -1 */
static int app_of(const char *s) {
    if (s[0] == '/') {                                                      /* /progs/x.mwp or /progs/x/x.mwp */
        char p[8]; copy(p, s, sizeof p); if (!mwfs_name_eq(p, "/progs/")) return -1;
        for (const char *q = s + 7; *q; q++) if (*q == '/') s = q + 1;
        if (s[0] == '/') s += 7;
    }
    char n[16]; copy(n, s, sizeof n);
    u32 k = 0; while (n[k]) k++;
    if (ends_with(n, ".mwp")) n[k - 4] = 0;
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

static int grid_cols(void) { int c = (VGA_WIDTH - ICON_X + DESK_COL_W - ICON_SLOT_W) / DESK_COL_W; return c < 1 ? 1 : c > GRID_C ? GRID_C : c; }
static int grid_rows(void) { int r = DESK_PER_COLUMN; return r < 1 ? 1 : r > GRID_R ? GRID_R : r; }
static int cell_x(int c) { return ICON_X + c * DESK_COL_W; }
static int cell_y(int r) { return ICON_Y + r * ICON_H; }
/* a live disc's INSTALL icon sits in the bottom right corner: the cells under it are not for others */
static int reserved(int c, int r) {
    return live_boot && cell_x(c) + ICON_SLOT_W > ICONI_X && cell_x(c) < ICONI_X + ICON_SLOT_W && cell_y(r) + ICON_H > ICONI_Y && cell_y(r) < ICONI_Y + ICON_H;
}

/* the cell saved for `name`; 1 = there is one */
static int saved_cell(const char *name, int *c, int *r) {
    u32 i = 0;
    while (i < pos_len) {
        char key[40]; u32 k = 0; int v[2] = { 0, 0 };
        while (i < pos_len && pos_buf[i] != '\t' && pos_buf[i] != '\n') { if (k < sizeof key - 1) key[k++] = pos_buf[i]; i++; }
        key[k] = 0;
        for (int f = 0; f < 2 && i < pos_len && pos_buf[i] == '\t'; f++) for (i++; i < pos_len && pos_buf[i] >= '0' && pos_buf[i] <= '9'; i++) v[f] = v[f] * 10 + pos_buf[i] - '0';
        while (i < pos_len && pos_buf[i] != '\n') i++;
        i++;
        if (mwfs_name_eq(key, name)) { *c = v[0]; *r = v[1]; return 1; }
    }
    return 0;
}

static const char *key_of(const item_t *it) { return it->trash ? TRASH_KEY : it->file; }

/* gives every icon its cell: the saved one first, then the Trash Can's corner, then the free cells column by column */
static void layout(void) {
    u8 used[GRID_C][GRID_R], done[DESK_MAX];
    int C = grid_cols(), R = grid_rows();
    laid_w = VGA_WIDTH; laid_h = VGA_HEIGHT;
    for (int c = 0; c < C; c++) for (int r = 0; r < R; r++) used[c][r] = (u8)reserved(c, r);
    for (int n = 0; n < count; n++) {
        int c, r; done[n] = 0;
        if (!saved_cell(key_of(&items[n]), &c, &r) || c >= C || r >= R || used[c][r]) continue;
        items[n].col = (u8)c; items[n].row = (u8)r; used[c][r] = 1; done[n] = 1;
    }
    for (int n = 0; n < count; n++) {
        if (done[n] || !items[n].trash) continue;
        for (int i = C * R - 1; i >= 0; i--) if (!used[i / R][i % R]) { items[n].col = (u8)(i / R); items[n].row = (u8)(i % R); used[i / R][i % R] = 1; done[n] = 1; break; }
    }
    for (int n = 0, i = 0; n < count; n++) {
        if (done[n]) continue;
        while (i < C * R - 1 && used[i / R][i % R]) i++;
        items[n].col = (u8)(i / R); items[n].row = (u8)(i % R); used[i / R][i % R] = 1;
    }
}

static void save_positions(void) {
    pos_len = 0; pos_buf[0] = 0;
    for (int n = 0; n < count; n++) {
        append_str(pos_buf, &pos_len, POS_MAX, key_of(&items[n])); append_str(pos_buf, &pos_len, POS_MAX, "\t");
        append_uint(pos_buf, &pos_len, POS_MAX, items[n].col); append_str(pos_buf, &pos_len, POS_MAX, "\t");
        append_uint(pos_buf, &pos_len, POS_MAX, items[n].row); append_str(pos_buf, &pos_len, POS_MAX, "\n");
    }
    int was = vfs_priv; vfs_priv = 1; vfs_write(POS_FILE, (const u8 *)pos_buf, pos_len, 0); vfs_priv = was;
}

static void first_start(void) {
    int was = vfs_priv; vfs_priv = 1;
    vfs_mkdir("/usr"); vfs_mkdir(DESK_DIR);
    for (int i = 0; i < 5; i++) {
        char p[64], t[40];
        char dir[32];
        u32 k = 0; join(dir, sizeof dir, "/progs", apps[i], "");
        for (k = 7; dir[k]; k++) if (dir[k] >= 'A' && dir[k] <= 'Z') dir[k] = (char)(dir[k] + 32);
        join(t, sizeof t, dir, apps[i], ".mwp");
        vfs_node_t n;
        vfs_mkdir(dir);
        if (vfs_stat(t, &n) != MWFS_OK) put_file(t, "builtin\n");             /* the app is part of the kernel: this stands for it in /progs */
        join(p, sizeof p, DESK_DIR, apps[i], ".mwp.lnk");
        put_file(p, t);
    }
    vfs_priv = was;
}

void desk_rescan(void) {
    vfs_node_t d;
    if (vfs_stat(DESK_DIR, &d) != MWFS_OK) { first_start(); fs_rescan_progs(); if (vfs_stat(DESK_DIR, &d) != MWFS_OK) { count = 0; return; } }
    mwfs_vol_t *v = fs_root();
    mwfs_dirent_t e;
    count = 0; editing = -1; drag = -1; dragging = 0;                         /* the icons may have moved */
    for (u32 i = 0; v && count < DESK_MAX - 1 && mwfs_dir_nth(v, d.ino, i, &e) == 1; i++) {
        item_t *it = &items[count++];
        it->trash = 0;
        copy(it->file, e.name, sizeof it->file);
        it->lnk = e.type == MWFS_T_FILE && ends_with(e.name, ".lnk");
        join(it->target, sizeof it->target, DESK_DIR, e.name, "");
        if (it->lnk) {
            u32 len = 0, k = 0; char text[TARGET_MAX];
            if (vfs_read(it->target, (u8 *)text, sizeof text - 1, &len, 0) != MWFS_OK) len = 0;
            while (k < len && text[k] != '\n' && text[k] != '\r') k++;
            text[k] = 0;
            copy(it->target, text, sizeof it->target);
        }
    }
    item_t *can = &items[count++];                                              /* the Trash Can: not a file of the folder, always there */
    copy(can->file, "Trash Can", sizeof can->file); copy(can->target, TRASH_DIR, sizeof can->target);
    can->lnk = 0; can->trash = 1;
    pos_len = 0;
    if (vfs_read(POS_FILE, (u8 *)pos_buf, POS_MAX - 1, &pos_len, 0) != MWFS_OK) pos_len = 0;
    layout();
}

int desk_count(void) { return count; }
int desk_is_lnk(int n) { return n >= 0 && n < count && items[n].lnk; }
int desk_is_trash(int n) { return n >= 0 && n < count && items[n].trash; }
int desk_is_app(const char *name) { return app_of(name) >= 0; }
static void relay(void) { if (laid_w != VGA_WIDTH || laid_h != VGA_HEIGHT) layout(); }   /* the screen changed size */
int desk_x(int n) { relay(); return cell_x(items[n].col); }
int desk_y(int n) { relay(); return cell_y(items[n].row); }
int desk_hit(int mx, int my) {
    for (int n = 0; n < count; n++) {
        int x = desk_x(n), y = desk_y(n);
        if (mx >= x && mx < x + ICON_W && my >= y && my < y + ICON_H) return n;
    }
    return -1;
}

static void open_trash(void) {
    int was = vfs_priv; vfs_priv = 1; vfs_mkdir(TRASH_DIR); vfs_priv = was;
    files_show(TRASH_DIR);
}

/* A .mwpkg is installed by MiniWin Setup (/progs/setup, sdk/installer/setup.c): 0 = started */
const char *desk_open_package(const char *path) {
    int slot = prog_find_by_name("SETUP.mwp");
    return slot < 0 ? "Setup is not installed." : pw_launch_args(slot, prog_name_of(slot), path);
}

/* Is this .mwp a setup program made by tools/mwsetup.py ("MWPO" just before its 32-byte trailer)? Its package can be installed from anywhere. */
int desk_is_setup(const char *path) {
    vfs_node_t n;
    mwfs_ino_t ino;
    u8 tail[4];
    if (vfs_stat(path, &n) != MWFS_OK || n.type != MWFS_T_FILE || !mwfs_ino_get(&vfs_vols[n.vol], n.ino, &ino) || ino.size < 40) return 0;
    if (mwfs_pread(&vfs_vols[n.vol], &ino, ino.size - 36, tail, 4) != 4) return 0;
    return tail[0] == 'M' && tail[1] == 'W' && tail[2] == 'P' && tail[3] == 'O';
}

void desk_open_target(const char *t) {
    if (!t[0] || desk_open_app(t)) return;
    vfs_node_t n;
    if (t[0] == '/' && vfs_stat(t, &n) == MWFS_OK) {
        if (n.type == MWFS_T_DIR) { files_show(t); return; }
        const char *leaf = n.leaf;
        if (ends_with(leaf, ".lnk")) {                                         /* one step only: a shortcut to a shortcut does not loop */
            char text[TARGET_MAX]; u32 len = 0, k = 0;
            if (vfs_read(t, (u8 *)text, sizeof text - 1, &len, 0) != MWFS_OK) return;
            while (k < len && text[k] != '\n' && text[k] != '\r') k++;
            text[k] = 0;
            if (!ends_with(text, ".lnk")) desk_open_target(text);
            return;
        }
        if (ends_with(leaf, ".mwpkg")) { const char *why = desk_open_package(t); if (why) status = why; return; }
        if (ends_with(leaf, ".mwp") && desk_is_setup(t)) { const char *why = desk_open_package(t); if (why) status = why; return; }
        if (ends_with(leaf, ".mwp")) {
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
    if (desk_is_trash(n)) open_trash();
    else if (n >= 0 && n < count) desk_open_target(items[n].target);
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
    if (it->trash) { blit_icon32(x, y, ICONC_TRASH); return; }
    int a = app_of(t);
    if (a >= 0) { blit_icon32(x, y, app_icon[a]); return; }
    vfs_node_t n;
    int path = t[0] == '/' && vfs_stat(t, &n) == MWFS_OK;
    if (path && n.type == MWFS_T_DIR) { blit_icon32(x, y, ICONC_FILES); return; }
    const char *leaf = path ? n.leaf : t;
    int slot = (!path || ends_with(leaf, ".mwp")) ? prog_find_by_name(leaf) : -1;
    if (slot >= 0) { const u32 *own = mwp_icon32_of(slot); if (own) blit_rgba32(x, y, own); else blit_icon32(x, y, ICONC_PROG); return; }
    blit_icon32(x, y, path ? ICONC_DOC : ICONC_TERM);                           /* a file, or a command */
}

void desk_draw(void) {
    for (int k = 0; k < count; k++) {
        const item_t *it = &items[k];
        int x = desk_x(k), y = desk_y(k), gx = x + (ICON_SLOT_W - ICON_GLYPH_W) / 2;
        char name[40], stem[10], ext[14];
        copy(name, it->file, sizeof name);
        u32 n = 0; while (name[n]) n++;
        int dot = -1; for (u32 i = 0; i < n; i++) if (name[i] == '.' && (dot < 0 || !it->lnk) && !it->trash) dot = (int)i;   /* a shortcut keeps ".mwp.lnk" whole */
        u32 sl = dot > 0 ? (u32)dot : n, s = 0, e = 0;          /* second line: ".mwp.lnk", ".mwp (2).lnk" */
        for (; s < sl && s < 9; s++) stem[s] = name[s];
        if (sl > 9 && !it->trash) stem[8] = '~';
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
        join(path, sizeof path, dir, leaf, ".lnk");
        vfs_node_t n;
        if (vfs_stat(path, &n) == MWFS_OK) continue;
        e = put_file(path, target);
    }
    vfs_priv = was;
    fx_resync_desktop();
    return e;
}

void desk_copy_shortcut(int n) {
    if (n < 0 || n >= count || items[n].trash) return;
    char name[40]; copy(name, items[n].file, sizeof name);
    u32 l = 0; while (name[l]) l++;
    char target[TARGET_MAX]; copy(target, items[n].target, sizeof target);
    if (desk_make_shortcut(DESK_DIR, name, target) != MWFS_OK) status = "The shortcut could not be created.";
}


static void changed(void) { fx_resync_desktop(); fx_refresh_all(); }        /* the desktop, and any MiniFiles window showing it or the can */
void desk_delete(int n) {
    if (n < 0 || n >= count || items[n].trash) return;
    char path[64]; join(path, sizeof path, DESK_DIR, items[n].file, "");
    int was = vfs_priv; vfs_priv = 1;                                          /* the desktop is the user's, whatever folder it sits in */
    int e = trash_put(path);
    vfs_priv = was;
    status = e == MWFS_OK ? "Moved to the Trash Can." : mwfs_err_text(e);
    changed();
}

void desk_empty_trash(void) {
    int e = trash_empty();
    status = e == MWFS_OK ? "The Trash Can is empty." : mwfs_err_text(e);
    changed();
}

/* ---- dragging ---- */
int desk_dragging(void) { return dragging; }
void desk_press_file(const char *path, int mx, int my) {
    copy(drag_path, path, sizeof drag_path);
    drag = DRAG_FILE; dragging = 0; press_x = mx; press_y = my;
}
static void move_to_cell(int n, int x, int y);
/* As Windows does: a thing is moved to the desktop; a program, or what the user may not move, gets a shortcut instead. On the Trash Can it is deleted. */
static void drop_file(int mx, int my) {
    char leaf[40], to[VFS_PATH_MAX];
    int l = 0, a = 0; while (drag_path[l]) { if (drag_path[l] == '/') a = l + 1; l++; }
    copy(leaf, drag_path + a, sizeof leaf);
    int hit = desk_hit(mx, my), e;
    if (hit >= 0 && items[hit].trash) {
        e = trash_put(drag_path);
        status = e == MWFS_OK ? "Moved to the Trash Can." : mwfs_err_text(e);
        changed(); return;
    }
    join(to, sizeof to, DESK_DIR, leaf, "");
    vfs_node_t nd;
    if (vfs_stat(to, &nd) == MWFS_OK && a > 1 && vfs_stat(drag_path, &nd) == MWFS_OK) {
        vfs_node_t there; vfs_stat(to, &there);
        if (there.vol == nd.vol && there.ino == nd.ino) return;              /* it is already on the desktop */
    }
    int program = ends_with(leaf, ".mwp") || vfs_may_change(drag_path) != MWFS_OK;
    int was = vfs_priv; vfs_priv = 1;
    e = program ? MWFS_E_PERM : vfs_mv(drag_path, to);                       /* fails when the name is taken or the volume differs */
    vfs_priv = was;
    if (e == MWFS_OK) status = "Moved to the desktop.";
    else {
        e = desk_make_shortcut(DESK_DIR, leaf, drag_path);
        status = e == MWFS_OK ? "Shortcut put on the desktop." : mwfs_err_text(e);
    }
    changed();
    for (int n = 0; n < count; n++) if (mwfs_name_eq(items[n].file, leaf)) { move_to_cell(n, mx - ICON_SLOT_W / 2, my - ICON_GLYPH_H / 2); break; }
}
void desk_press(int n, int mx, int my) {
    if (n < 0 || n >= count || editing >= 0) return;
    drag = n; dragging = 0; press_x = mx; press_y = my; grab_x = mx - desk_x(n); grab_y = my - desk_y(n);
}
void desk_motion(int mx, int my) {
    int dx = mx - press_x, dy = my - press_y;
    if (drag != -1 && (dx > 4 || dx < -4 || dy > 4 || dy < -4)) dragging = 1;
}
void desk_release(int mx, int my, int over_window) {
    int n = drag, was = dragging;
    drag = -1; dragging = 0;
    if (was && n == DRAG_FILE && !over_window) drop_file(mx, my);
    if (!was || n < 0 || n >= count || over_window) return;
    int hit = desk_hit(mx, my);
    if (hit >= 0 && hit != n && items[hit].trash) { desk_delete(n); return; }
    move_to_cell(n, mx - grab_x, my - grab_y);
}
/* the free cell nearest to where the icon was let go */
static void move_to_cell(int n, int x, int y) {
    int C = grid_cols(), R = grid_rows();
    int best = -1, far = 0x7FFFFFFF;
    for (int c = 0; c < C; c++) for (int r = 0; r < R; r++) {
        int taken = reserved(c, r);
        for (int k = 0; k < count && !taken; k++) if (k != n && items[k].col == c && items[k].row == r) taken = 1;
        int ex = cell_x(c) - x, ey = cell_y(r) - y, d = ex * ex + ey * ey;
        if (!taken && d < far) { far = d; best = c * GRID_R + r; }
    }
    if (best < 0) return;
    if (items[n].col == best / GRID_R && items[n].row == best % GRID_R) return;
    items[n].col = (u8)(best / GRID_R); items[n].row = (u8)(best % GRID_R);
    save_positions();
}
void desk_draw_drag(int mx, int my) {
    if (dragging && drag == DRAG_FILE) {
        int l = 0, a = 0; while (drag_path[l]) { if (drag_path[l] == '/') a = l + 1; l++; }
        blit_icon32(mx - 16, my - 16, ICONC_DOC); font_draw_k(mx + 18, my - 6, drag_path + a, 0x000000u);
        return;
    }
    if (!dragging || drag < 0 || drag >= count) return;
    int x = mx - grab_x, y = my - grab_y, gx = x + (ICON_SLOT_W - ICON_GLYPH_W) / 2;
    glyph(gx, y, &items[drag]);
    if (items[drag].lnk) arrow(gx, y + ICON_GLYPH_H - 11);
}

/* ---- Rename: a box under the icon (ui/textfield.h, so Hangul works). The whole name is edited, extension and all. ---- */
int desk_editing(void) { return editing >= 0; }

void desk_rename(int n) {
    if (n < 0 || n >= count || items[n].trash) return;
    copy(edit_name, items[n].file, sizeof edit_name);
    u32 l = 0; while (edit_name[l]) l++;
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
    if (pos_len) { copy(items[n].file, leaf, sizeof items[n].file); save_positions(); }   /* the icon stays where it was put */
    fx_resync_desktop();
}

void desk_key(int k) {
    if (editing < 0) return;
    if (k == '\n') { tf_ime_flush(); commit(); }
    else if (k == 27) { tf_ime_flush(); editing = -1; }
    else if (k != KEY_NONE) tf_key(&edit_tf, edit_name, 31, TF_NAME, k, 0);      /* the whole name, extension and all */
}

void desk_click(int mx, int my) {
    if (editing < 0) return;
    int x = desk_x(editing) < 8 ? 0 : desk_x(editing) - 8, y = desk_y(editing) + ICON_GLYPH_H + 2;
    if (mx >= x && mx < x + DESK_EDIT_W && my >= y && my < y + FONT_CELL + 6) tf_mouse_down(&edit_tf, edit_name, TF_NAME, mx, keyboard_shift_held());
    else { tf_ime_flush(); commit(); }                                          /* a click elsewhere keeps the new name, as in MiniFiles */
}
