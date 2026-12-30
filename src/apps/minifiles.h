/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_MINIFILES_H
#define MW_APPS_MINIFILES_H
#include "fs/vfs/vfs.h"
#include "gfx/font/font.h"
#include "kernel/types.h"
#include "ui/menubar.h"
#include "ui/textfield.h"
#include "ui/theme.h"
#include "ui/window.h"

/* apps/minifiles.h -- MINIFILES.MWP, the file manager, laid out like the Windows 95 Explorer (1.1-alpha-10).
 *
 *   +--------------------------------------------------------------+
 *   | MINIFILES.MWP                                        _ [] X  |  title bar (with its icon)
 *   | File  Edit  View  Tools  Help                                |  menu bar (ui/menubar.h)
 *   | [^][+] [Copy][Cut][Paste] [x][~][PC]                         |  tool bar
 *   | All Folders      | Contents of '/home/docs'                       |
 *   | [-] MiniWin      | Name        Size    Type    Modified      |  left: the folder tree (+/- to open and close)
 *   |   [+] docs       | NEWDOC.TXT  12 B    Text    26-10-25      |  right: the folder's contents, in columns
 *   |   [+] progs      | ...                                       |
 *   | 4 object(s)        | 1.2 KB  | Free: 520 KB                  |  status bar
 *   +--------------------------------------------------------------+
 *
 * The tree and the list both read the REAL directories of the root filesystem (MWFS, via vfs.h) -- before alpha-10 this
 * window showed a flat list of "documents" and "programs" taken from the slot index. Folders can be made, renamed, copied (files),
 * moved and deleted here. The Disks view (View menu) is the old DISKS tab: the IDE disks and their partitions, and INSTALL, which
 * types `os-inst <id>` into MiniShell (the one place that asks for a confirmation and prints the progress).
 *
 * Two files are special because the rest of the OS is built around slots: /home/docs holds what Notepad and the desktop show, /progs what
 * Start menu and desktop run. Changing either folder from here goes through the slot API (fs_delete_slot, prog_delete_slot) or ends
 * with fx_resync_desktop() so the desktop icons never disagree with the disk.
 *
 * Window plumbing follows Terminal's pattern exactly (window.h / windows.h / taskbar.h / compose.h / input.h each know about
 * WIN_ID_FILES); this file holds the window's own state, geometry, drawing and click handling.
 * Requires: vfs.h, fs.h, storage.h, ui/icon16.h, menubar.h, scrollbar.h, Notepad's open_document_slot(), mwp.h, term_*. */

#define FX_TREE_MAX    128         /* folders shown in the tree at once (an opened folder inserts its sub-folders) */
#define FX_ROWS_MAX    192         /* entries listed from one folder (more are cut off, and the status bar says so) */
#define FX_NAME        32          /* MWFS_NAME_MAX + 1 */
#define FX_ROW_H       16          /* one 16x16 icon */
#define FX_HDR_H       16          /* pane headers and the column header row */
#define FX_TOOL_H      20
#define FX_SAVED_MAX   24          /* opened folders remembered across a tree rebuild */
#define SB_OWNER_FILES_TREE 26     /* the first of FILES_MAX owner ids (26 .. 29) of the folder trees' scroll bars, one per MiniFiles window (the list's bar is registered under the window id); see ui/scrollbar.h */

#define FK_DIR   0                 /* order matters: folders sort before files */
#define FK_FILE  1
#define FK_DISK  2                 /* Disks view only: a whole device ("ide100") */
#define FK_PART  3                 /* Disks view only: a partition ("ide102") */

typedef struct { char name[FX_NAME]; int parent; u8 depth, expanded, has_kids, mount; } fx_node_t;
typedef struct { char name[FX_NAME]; char note[12]; u32 size, stamp; u8 kind, icon, bad, dev; } fx_row_t;

/* 1.1-alpha-15-s: MiniFiles can be open FILES_MAX = 4 times. Everything one window keeps is a files_t (files_st[], one per window, window ids WIN_ID_FILES + 0 .. 3), and the old
 * names (fx_tree_n, files_scroll, fx_cwd, fx_edit ...) are macros for the fields of the ACTIVE one, files_idx -- the same way as MiniShell's term_*. The rule that keeps it honest:
 * files_idx is always the window the user is working in (the one clicked or with the keyboard focus); a window that is only looked at for a moment -- drawing it, its scroll bar,
 * a refresh -- is selected with files_push() and given back with files_pop(). The tree, the saved open folders and the list live on the heap from the moment the window is opened
 * until it is closed (about 18 KB each); the Copy / Cut clipboard (fx_clip) is shared by all of them, as a clipboard should be. */
typedef struct {
    int tree_n, tree_sel, tscroll;                  /* the folder tree: rows used, the selected one, how far it is scrolled */
    fx_node_t *tree;                                /* FX_TREE_MAX nodes */
    char (*saved)[VFS_PATH_MAX];                    /* FX_SAVED_MAX paths: the folders that were open across a tree rebuild */
    fx_row_t *rows;                                 /* FX_ROWS_MAX rows of the list */
    int row_count, sel, scroll;
    char cwd[VFS_PATH_MAX];
    int sort_key, sort_desc, armed, truncated;
    u32 ndirs, nfiles, bytes;
    char msg[56];
    int btn_pressed, last_row, last_node; u32 last_tick;
    int edit, edit_len; char edit_buf[FX_NAME]; tf_t tf;        /* an inline rename on the selected row */
    int started;
} files_t;
extern files_t files_st[FILES_MAX];
#define fxs (files_st[files_idx])
#define fx_tree      (fxs.tree)
#define fx_saved     (fxs.saved)
#define fx_tree_n    (fxs.tree_n)
#define fx_tree_sel  (fxs.tree_sel)
#define fx_tscroll   (fxs.tscroll)
#define files_rows   (fxs.rows)
#define files_row_count (fxs.row_count)
#define files_sel    (fxs.sel)
#define files_scroll (fxs.scroll)
#define fx_cwd       (fxs.cwd)
#define fx_sort_key  (fxs.sort_key)
#define fx_sort_desc (fxs.sort_desc)
#define fx_armed     (fxs.armed)
#define fx_truncated (fxs.truncated)
#define fx_ndirs     (fxs.ndirs)
#define fx_nfiles    (fxs.nfiles)
#define fx_bytes     (fxs.bytes)
#define files_msg    (fxs.msg)
#define fx_btn_pressed (fxs.btn_pressed)
#define fx_last_row  (fxs.last_row)
#define fx_last_node (fxs.last_node)
#define fx_last_tick (fxs.last_tick)
#define fx_edit      (fxs.edit)
#define fx_edit_len  (fxs.edit_len)
#define fx_edit_buf  (fxs.edit_buf)
#define fx_tf        (fxs.tf)
#define fx_started   (fxs.started)
#define files_tree_owner() (SB_OWNER_FILES_TREE + files_idx)   /* the active window's tree scroll bar */

const char *pm_help(void);          /* ui/ctxmenu.h: the help line of the right-click menu item under the pointer, or 0 */
/* The old DISKS view is gone (1.1-alpha-12): the disks and their partitions are what /mnt shows now, so "Disks view" simply means
 * "the current folder is /mnt". Mounted partitions inside it open as folders; the others are mounted from the tool bar. */
#define fx_view_disks (fx_cwd_is("/mnt"))


void files_set_msg(const char *s);

/* ---------------------------------------------------------------- small helpers */
static inline char fx_up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }

typedef struct { int n; char names[48][FX_NAME]; } fx_kids_t;

/* ---------------------------------------------------------------- geometry */
static inline int files_btn_close_x(void) { return win_btn_close_x(&files_win, 2); }
static inline int files_btn_max_x(void)   { return win_btn_max_x(&files_win, 2); }
static inline int files_btn_min_x(void)   { return win_btn_min_x(&files_win, 2); }
static inline int files_btn_y(void)       { return win_btn_y(&files_win, 1); }
int files_close_hit(int px, int py);
int files_min_hit(int px, int py);
int files_max_hit(int px, int py);
int files_titlebar_drag_hit(int px, int py);

static inline int fx_tool_y(void)      { return files_win.y + TITLEBAR_H + MB_H + 2; }
static inline int fx_body_y(void)      { return fx_tool_y() + FX_TOOL_H + 2; }
static inline int files_status_y(void) { return files_win.y + files_win.h - 16; }
static inline int fx_body_h(void)      { return files_status_y() - 3 - fx_body_y(); }
static inline int fx_tree_x(void)      { return files_win.x + 4; }
static inline int fx_tree_w(void)      { int w = files_win.w * 3 / 10; return w < 110 ? 110 : (w > 170 ? 170 : w); }
static inline int fx_pane_x(void)      { return fx_tree_x() + fx_tree_w() + 4; }
static inline int fx_pane_w(void)      { return files_win.x + files_win.w - 4 - fx_pane_x(); }
/* the tree's list area, and the list's */
static inline int fx_tl_y(void) { return fx_body_y() + FX_HDR_H; }
static inline int fx_tl_h(void) { return fx_body_h() - FX_HDR_H; }
static inline int files_list_x(void) { return fx_pane_x(); }
static inline int files_list_y(void) { return fx_body_y() + 2 * FX_HDR_H; }
static inline int files_list_w(void) { return fx_pane_w(); }
static inline int files_list_h(void) { return fx_body_h() - 2 * FX_HDR_H; }
int fx_tree_vis(void);
static inline int files_visible_rows(void) { int n = (files_list_h() - 4) / FX_ROW_H; return n < 1 ? 1 : n; }
int files_in_tree(int px, int py);

#define FX_SIZE_W 72
#define FX_TYPE_W 76
#define FX_MOD_W  104
#define FX_NAME_MIN 130
/* Which columns fit, and where they start. Narrow windows lose Type first, then Modified, then Size. */
typedef struct { int name_end, size_x, type_x, mod_x, show_size, show_type, show_mod, right; } fx_cols_t;

typedef struct { int in_mnt; int vol; int progs; } fx_ls_ctx_t;

int fx_cwd_is(const char *p);

void fx_resync_desktop(void);
void fx_free_invalidate(void);

/* Re-reads the tree (remembering which folders were open) and the list. Call after anything changed on disk. */
void fx_refresh_all(void);

void fx_select(int ri);

void files_open_window(void);
void files_close_window(int id);       /* closes the MiniFiles window `id` and gives its memory back */

/* Open a folder / run a program / open a document / (in /mnt) open a disk's volume */
void fx_open_row(int ri);
void fx_make_shortcut(int ri, int on_desktop);
void files_show(const char *path);

void fx_delete_action(void);
void fx_type_into_shell(const char *cmd, const char *arg);   /* typed into MiniShell's input line, not run */
void fx_restore_action(void);
void fx_row_path(const fx_row_t *r, char *out);   /* the full path of a row */

void fx_new_folder(void);
void fx_begin_rename(void);
void fx_commit_rename(void);
void fx_copy_action(int cut);
void fx_paste_action(void);
void fx_set_view(int disks);
void fx_sort_by(int key);

/* ---------------------------------------------------------------- tool bar */
enum { FB_UP, FB_NEW, FB_COPY, FB_CUT, FB_PASTE, FB_DELETE, FB_REFRESH, FB_VIEW, FB_MOUNT, FB_UNMOUNT, FB_INSTALL, FB_COUNT };

int fx_btn_enabled(int b);

/* ---------------------------------------------------------------- menus */
#define FILES_MENU_N 5
extern const mb_menu_t files_menus[FILES_MENU_N];
void files_menu_action(int menu, int item);

/* ---------------------------------------------------------------- input */
/* A click inside the window's content (the caller has already handled the title-bar buttons, the menu bar, dragging and the
 * scroll bars). */
/* Is (px, py) on the inline rename box of the selected row? */
int fx_rename_hit(int px, int py);
void files_click(int mx_, int my_, u32 now, u32 dbl_window);

/* Mouse released: fire the tool bar button that was pressed if the cursor is still over it. */
void files_release(int mx_, int my_);

/* Keyboard (the window has focus): arrows move, Enter opens, Backspace / Left goes up; while renaming, typing edits the name. */
void files_key(int k);

void draw_files_window(void);

#endif
