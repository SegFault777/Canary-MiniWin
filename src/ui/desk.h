/* SPDX-License-Identifier: GPL-3.0-only */
/* desk.h -- the desktop is the folder /usr/desk (1.1-alpha-15-ai). An icon is a file or folder in it; a ".LNK" file is a shortcut: one line of text, its
 * TARGET -- an absolute path (a program, a document, a folder), a program's name, or any MiniShell command. */
#ifndef MW_UI_DESK_H
#define MW_UI_DESK_H

#define DESK_DIR "/usr/desk"
#define DESK_MAX 30

void desk_rescan(void);                       /* reads the folder again (made, with the shortcuts to the built-in apps, when it is missing) */
int  desk_count(void);
void desk_draw(void);
void desk_open(int n);                        /* the n-th icon */
void desk_open_target(const char *target);    /* what a shortcut's line names */
int  desk_open_app(const char *name);         /* 1 = `name` is a built-in app (NOTEPAD.MWP ...) and it was opened */
int  desk_is_lnk(int n);
void desk_copy_shortcut(int n);               /* a second shortcut to the same thing, on the desktop */
void desk_delete(int n);                      /* removes a shortcut (only a shortcut) */
void desk_rename(int n);                      /* opens the name box of an icon */
int  desk_editing(void);
void desk_key(int k);                         /* while editing: typing, Enter keeps, Esc drops */
void desk_click(int mx, int my);              /* while editing: a click in the box moves the caret, elsewhere keeps the name */
/* writes "<dir>/<name>.LNK" pointing to `target`; a number is added when the name is taken. 0 = done, else an MWFS_E_ code */
int  desk_make_shortcut(const char *dir, const char *name, const char *target);

#endif
