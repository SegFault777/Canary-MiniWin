/* SPDX-License-Identifier: GPL-3.0-only */
/* desk.h -- the desktop is the folder /usr/desk (1.1-alpha-15-ai). An icon is a file or folder in it; a ".lnk" file (".lnk" too) is a shortcut: one line of text, its
 * TARGET -- an absolute path (a program, a document, a folder), a program's name, or any MiniShell command. */
#ifndef MW_UI_DESK_H
#define MW_UI_DESK_H

#define DESK_DIR "/usr/desk"
#define DESK_MAX 31                        /* 30 things of the folder and the Trash Can */

void desk_rescan(void);                       /* reads the folder again (made, with the shortcuts to the built-in apps, when it is missing) */
int  desk_count(void);
int  desk_x(int n);                           /* where the n-th icon is: a cell of the grid, the one it was dragged to if any */
int  desk_y(int n);
int  desk_hit(int mx, int my);                /* the icon under the pointer, else -1 */
int  desk_is_trash(int n);
/* dragging: press on an icon, move with the button down, release. `over_window` = the pointer is over a window, the taskbar or a menu: nothing is dropped there */
void desk_press(int n, int mx, int my);
void desk_press_file(const char *path, int mx, int my);   /* a file or folder of MiniFiles, on its way to the desktop */
void desk_motion(int mx, int my);
void desk_release(int mx, int my, int over_window);
int  desk_dragging(void);
void desk_draw_drag(int mx, int my);          /* the icon that follows the pointer */
void desk_draw(void);
void desk_open(int n);                        /* the n-th icon */
void desk_open_target(const char *target);    /* what a shortcut's line names */
int  desk_open_app(const char *name);         /* 1 = `name` is a built-in app (NOTEPAD.mwp ...) and it was opened */
int  desk_is_lnk(int n);
void desk_copy_shortcut(int n);               /* a second shortcut to the same thing, on the desktop */
void desk_delete(int n);                      /* moves the thing to the Trash Can */
void desk_empty_trash(void);
const char *desk_open_package(const char *path);  /* a .mwpkg: MiniWin Setup; 0 = started */
int  desk_is_setup(const char *path);              /* a setup .mwp that carries its package */
int  desk_is_app(const char *name);              /* is this /progs name one of MiniWin's own apps? */
void desk_rename(int n);                      /* opens the name box of an icon */
int  desk_editing(void);
void desk_key(int k);                         /* while editing: typing, Enter keeps, Esc drops */
void desk_click(int mx, int my);              /* while editing: a click in the box moves the caret, elsewhere keeps the name */
/* writes "<dir>/<name>.lnk" pointing to `target`; a number is added when the name is taken. 0 = done, else an MWFS_E_ code */
int  desk_make_shortcut(const char *dir, const char *name, const char *target);

#endif
