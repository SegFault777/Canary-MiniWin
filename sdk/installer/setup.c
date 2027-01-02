/* SPDX-License-Identifier: GPL-3.0-only */
/* setup.c -- MiniWin Setup (SDK 4.1): installs a .mwpkg (the path is its argument), or the package it carries itself when tools/mwsetup.py made a
 * setup .mwp of it (such a file outside /progs is handed to this program too). Welcome -> license -> ready -> done; a program installed this way can be removed by running its setup again.
 * What was installed is listed in /progs/<name>/setup.inf. A folder that has no setup.inf is not touched (it was not installed by Setup). */
/* @mwp large */
#include "../include/miniwin.h"
#include "../include/mw_pkg.h"

#define W 380
#define H 250
enum { P_ERROR, P_WELCOME, P_LICENSE, P_READY, P_DONE };

static unsigned char *pkg;
static unsigned int pkg_len;
static const char *problem = "", *done_text = "";
static int page, shortcut, agreed, scroll, installed;
static char inf[4096];                     /* "#title\n", then one relative path per line */

static void join(char *out, unsigned int cap, const char *a, const char *b, const char *c) {
    unsigned int n = 0;
    const char *part[3] = { a, b, c };
    for (int i = 0; i < 3; i++) for (const char *s = part[i]; *s && n < cap - 1; s++) out[n++] = *s;
    out[n] = 0;
}
static void folder(char *out, unsigned int cap, const char *rel) { join(out, cap, "/progs/", mw_pkg_name(pkg), rel); }
static void lnk_path(char *out, unsigned int cap) { join(out, cap, "/usr/desk/", mw_pkg_name(pkg), ".lnk"); }

/* reads the whole file at `path` */
static unsigned char *read_all(const char *path, unsigned int *len) {
    int size = sys.file_size(path);
    if (size <= 0) return 0;
    unsigned char *b = (unsigned char *)sys.mem_alloc((unsigned int)size);
    if (!b || sys.file_read(path, b, (unsigned int)size) != size) return 0;
    *len = (unsigned int)size;
    return b;
}
static void open_package(void) {
    unsigned int len = 0;
    if (sys.args[0]) {
        pkg = read_all(sys.args, &len);
        if (!pkg) { problem = "The package cannot be read."; return; }
    }
    if (!sys.args[0] || (len >= 4 && mw_pkg_u32(pkg) != MW_PKG_MAGIC)) {   /* the package a setup .mwp carries: ...code, package, length, "MWPO", trailer */
        unsigned char *me = sys.args[0] ? pkg : read_all(sys.app_file, &len);
        unsigned int n = me && len > 40 && mw_pkg_u32(me + len - 36) == MW_PKG_OVERLAY ? mw_pkg_u32(me + len - 40) : 0;
        if (!n || n > len - 40) { problem = "Open a .mwpkg file to install it."; return; }
        pkg = me + len - 40 - n; len = n;
    }
    if (!mw_pkg_check(pkg, len)) { problem = "The package is damaged."; return; }
    pkg_len = len;
}

static int read_inf(void) {
    char p[96];
    folder(p, sizeof p, "/setup.inf");
    int n = sys.file_read(p, inf, sizeof inf - 1);
    inf[n > 0 ? n : 0] = 0;
    return n > 0;
}
/* "/progs/<name>/<rel>"; with `make`, the folders on the way are made */
static void file_path(char *out, unsigned int cap, const char *rel, int make) {
    folder(out, cap, "/");
    unsigned int at = (unsigned int)mw_str_len(out);
    if (make) { out[at - 1] = 0; sys.dir_make(out); out[at - 1] = '/'; }
    for (unsigned int k = 0; rel[k] && at < cap - 1; k++) {
        if (rel[k] == '/' && make) { out[at] = 0; sys.dir_make(out); }
        out[at++] = rel[k];
    }
    out[at] = 0;
}
/* the next path setup.inf lists, starting at *s; 0 = no more */
static int next_listed(const char **s, char *rel, unsigned int cap) {
    while (**s) {
        unsigned int n = 0;
        while (**s && **s != '\n') { if (n < cap - 1) rel[n++] = **s; (*s)++; }
        if (**s) (*s)++;
        rel[n] = 0;
        if (mw_pkg_path_ok(rel, cap)) return 1;              /* the title line ("#...") is not a path */
    }
    return 0;
}
/* Removes every file the list names, and the folders inside the program's that are then empty. */
static void remove_listed(const char *s) {
    char p[96], rel[48];
    while (next_listed(&s, rel, sizeof rel)) {
        file_path(p, sizeof p, rel, 0);
        sys.file_delete(p);
        int base = 7 + mw_str_len(mw_pkg_name(pkg));          /* "/progs/<name>" */
        for (int k = mw_str_len(p) - 1; k > base; k--) if (p[k] == '/') { p[k] = 0; sys.file_delete(p); }
    }
}
static void uninstall(void) {
    char p[96];
    remove_listed(inf);
    lnk_path(p, sizeof p); sys.file_delete(p);
    folder(p, sizeof p, "/setup.inf"); sys.file_delete(p);
    folder(p, sizeof p, ""); sys.file_delete(p);
    done_text = "The program was removed.";
}

/* ---- the old version, kept in memory while the new one is written ---- */
static char old_inf[4096];
static unsigned char *old_data;
static unsigned int old_size[MW_PKG_FILES_MAX], old_count;

static int keep_old(void) {
    char p[96], rel[48];
    unsigned int total = 1, at = 0;
    const char *s = old_inf;
    mw_memcpy(old_inf, inf, sizeof old_inf);
    old_count = 0;
    while (old_count < MW_PKG_FILES_MAX && next_listed(&s, rel, sizeof rel)) {
        file_path(p, sizeof p, rel, 0);
        int n = sys.file_size(p);
        old_size[old_count++] = n > 0 ? (unsigned int)n : 0;
        total += n > 0 ? (unsigned int)n : 0;
    }
    old_data = (unsigned char *)sys.mem_alloc(total);
    if (!old_data) return 0;
    s = old_inf;
    for (unsigned int i = 0; i < old_count && next_listed(&s, rel, sizeof rel); i++) {
        file_path(p, sizeof p, rel, 0);
        if (old_size[i] && sys.file_read(p, old_data + at, old_size[i]) != (int)old_size[i]) return 0;
        at += old_size[i];
    }
    return 1;
}
static int restore_old(void) {
    char p[96], rel[48];
    unsigned int at = 0;
    const char *s = old_inf;
    int bad = 0;
    for (unsigned int i = 0; i < old_count && next_listed(&s, rel, sizeof rel); i++) {
        file_path(p, sizeof p, rel, 1);
        bad |= sys.file_write(p, old_data + at, old_size[i]);
        at += old_size[i];
    }
    folder(p, sizeof p, "/setup.inf");
    bad |= sys.file_write(p, old_inf, (unsigned int)mw_str_len(old_inf));
    return !bad;
}

static void install(void) {
    char p[96], list[4096];
    unsigned int used = 0;
    old_data = 0;
    if (installed && !keep_old()) { done_text = "Not enough memory. Nothing was changed."; return; }
    if (installed) remove_listed(old_inf);
    folder(p, sizeof p, "");
    sys.dir_make(p);
    list[used++] = '#';
    for (const char *s = mw_pkg_title(pkg); *s && used < 60; s++) list[used++] = *s;
    list[used++] = '\n';
    for (unsigned int i = 0; i < mw_pkg_count(pkg); i++) {
        mw_pkg_file_t f;
        mw_pkg_file(pkg, i, &f);
        for (const char *s = f.path; *s && used < sizeof list - 2; s++) list[used++] = *s;
        list[used++] = '\n';
        folder(p, sizeof p, "/setup.inf"); sys.file_write(p, list, used);       /* recorded before it is written: a failure can be undone */
        file_path(p, sizeof p, f.path, 1);
        if (sys.file_write(p, f.data, f.size)) {
            list[used] = 0;
            remove_listed(list);
            if (old_data) done_text = restore_old() ? "Disk full? The old version was kept." : "Write failed. Please install it again.";
            else { mw_memcpy(inf, list, used + 1); uninstall(); done_text = "Disk full? Nothing was installed."; }
            return;
        }
    }
    if (shortcut) {
        char target[96];
        file_path(target, sizeof target, mw_pkg_main(pkg), 0);
        lnk_path(p, sizeof p);
        sys.file_write(p, target, (unsigned int)mw_str_len(target));
    }
    done_text = "The program is installed.";
}

/* is the installed program the one this package is for? (the title recorded in setup.inf) */
static int same_title(void) {
    const char *s = inf, *t = mw_pkg_title(pkg);
    if (*s != '#') return 0;
    for (s++; *t; s++, t++) if (*s != *t) return 0;
    return *s == '\n';
}

static void choose_page(void) {
    char p[96];
    if (problem[0]) { page = P_ERROR; return; }
    installed = read_inf();
    if (installed && !same_title()) { problem = "This folder is used by another program."; page = P_ERROR; return; }
    folder(p, sizeof p, "");
    if (!installed && sys.file_size(p) != -2 && sys.dir_list(p, 0, 0) > 0) { problem = "This folder is used by another program."; page = P_ERROR; return; }
    page = P_WELCOME;
}

/* the license, wrapped, from line `scroll` */
static void license_text(int x, int y, int w, int rows) {
    const char *s = (const char *)pkg + MW_PKG_HEADER + mw_pkg_count(pkg) * MW_PKG_ENTRY;
    unsigned int left = mw_pkg_u32(pkg + 20);
    int cols = w / MW_FONT_W, line = 0;
    if (cols > 60) cols = 60;
    while (left && line < scroll + rows) {
        char text[64];
        int n = 0;
        while (left && *s != '\n' && n < cols) { if (*s != '\r') text[n++] = (unsigned char)*s >= 32 ? *s : ' '; s++; left--; }
        if (left && *s == '\n') { s++; left--; }
        else if (left) {                                      /* the line is full: go back to the last space */
            int k = n;
            while (k > 0 && text[k - 1] != ' ' && *s != ' ') k--;
            if (k > 0) { s -= n - k; left += (unsigned int)(n - k); n = k; }
            if (left && *s == ' ') { s++; left--; }
        }
        text[n] = 0;
        if (line >= scroll) mw_text(x, y + (line - scroll) * 13, text, MW_BLACK);
        line++;
    }
}

void mwp_entry(void) {
    mw_ui_t ui;
    mw_ui_init(&ui);
    if (sys.abi_version < 5 || sys.api_minor < 1) return;        /* API 5.1: app_file */
    sys.set_size(W, H);
    sys.set_title("SETUP");
    open_package();
    shortcut = pkg && pkg_len && (mw_pkg_u32(pkg + 16) & MW_PKG_DESKTOP) ? 1 : 0;
    choose_page();
    for (;;) {
        mw_ui_begin(&ui);
        int cw = (int)sys.screen_w, ch = (int)sys.screen_h, by = ch - 30;
        mw_fill_screen(mw_ui_color(MW_TH_FACE));
        int quit = ui.key == MW_KEY_ESC;
        if (page == P_ERROR) {
            mw_ui_label(12, 16, problem);
        } else {
            char t[128];
            join(t, sizeof t, mw_pkg_title(pkg), " ", mw_pkg_version(pkg));
            mw_ui_label(12, 12, t);
            mw_hline(8, 30, cw - 16, mw_ui_color(MW_TH_SHADOW));
        }
        if (page == P_WELCOME) {
            char t[96];
            join(t, sizeof t, "Publisher: ", mw_pkg_publisher(pkg), "");
            mw_ui_label(12, 44, "Welcome to Setup.");
            mw_ui_label(12, 62, t);
            if (installed) {
                mw_ui_label(12, 90, "It is already installed.");
                if (mw_ui_button(&ui, 12, by, 90, 20, "Remove")) { uninstall(); page = P_DONE; }
            }
            if (mw_ui_button(&ui, cw - 196, by, 90, 20, "Next >")) page = mw_pkg_u32(pkg + 20) ? P_LICENSE : P_READY;
        } else if (page == P_LICENSE) {
            int rows = (by - 70) / 13;
            mw_ui_box(12, 36, cw - 24, rows * 13 + 6, 1, mw_ui_color(MW_TH_FIELD));
            license_text(16, 39, cw - 32, rows);
            if (ui.key == MW_KEY_DOWN) scroll++;
            if (ui.key == MW_KEY_UP && scroll) scroll--;
            if (mw_ui_button(&ui, cw - 46, by - 24, 34, 18, "v")) scroll += rows - 1;
            if (mw_ui_button(&ui, cw - 84, by - 24, 34, 18, "^")) { scroll -= rows - 1; if (scroll < 0) scroll = 0; }
            mw_ui_checkbox(&ui, 12, by - 22, "I accept the license", &agreed);
            if (mw_ui_button(&ui, cw - 196, by, 90, 20, "Next >") && agreed) page = P_READY;
        } else if (page == P_READY) {
            char t[96];
            join(t, sizeof t, "Folder: /progs/", mw_pkg_name(pkg), "");
            mw_ui_label(12, 44, "Ready to install.");
            mw_ui_label(12, 62, t);
            mw_ui_checkbox(&ui, 12, 90, "Put a shortcut on the desktop", &shortcut);
            if (mw_ui_button(&ui, cw - 196, by, 90, 20, "Install")) { install(); page = P_DONE; }
        } else if (page == P_DONE) {
            mw_ui_label(12, 48, done_text);
        }
        if (mw_ui_button(&ui, cw - 100, by, 90, 20, page == P_DONE || page == P_ERROR ? "Close" : "Cancel")) quit = 1;
        mw_ui_end(&ui);
        if (quit) break;
    }
}
