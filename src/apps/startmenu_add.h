/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_STARTMENU_ADD_H
#define MW_APPS_STARTMENU_ADD_H

/* apps/startmenu_add.h -- start-menu shortcuts and folders (1.1-alpha-14): running a shortcut, and the "Add..." wizard.
 *
 * A shortcut is a small text file NAME.lnk (or .lnk) somewhere under /home/start on the root volume: "app:NOTEPAD" (also SETTING, WEB, TERM, FILES)
 * for a built-in program, "prog:NAME.mwp" for a file in /progs. A folder of the Programs menu is a directory under /home/start. The
 * menus themselves (ui/startmenu.h) only read them.
 *
 * The wizard follows the Windows 95 "Select Program Folder" dialog: step 1 picks the program, step 2 picks the folder -- a tree
 * that starts at "Start Menu", with a New Folder... button -- and Finish writes the shortcut. Folders may be nested two deep (that is
 * how many flyouts the menu has). It runs as a window of the program-window machinery (apps/progwin.h pw_launch_fn), like the
 * installer, so it needs no window code of its own; apps/installer.h's little helpers (ins_button, ins_wrap) draw its buttons and text.
 * On a live disc the root volume is in RAM: the shortcuts last until the next boot. */

/* 0 = started, otherwise a sentence for the status line */
const char *sm_launch(const char *lnk);

/* ---------------------------------------------------------------- the wizard */
#define SMA_ROWS 28
enum { SMA_PICK, SMA_FOLDER, SMA_DONE };
typedef struct { char label[34]; char target[40]; } sma_prog_t;
typedef struct { char path[112]; char name[34]; int depth; } sma_dir_t;
extern sma_prog_t *sma_prog;
extern sma_dir_t  *sma_dir;

typedef struct { char name[12][34]; int n; } sma_names_t;

/* Opens the wizard window; 0, or a sentence saying why not. */
const char *startmenu_add_open(void);

#endif
