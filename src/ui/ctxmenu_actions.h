/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_CTXMENU_ACTIONS_H
#define MW_UI_CTXMENU_ACTIONS_H

/* ui/ctxmenu_actions.h -- what the right-click menus hold and what their items do (the machinery is ui/ctxmenu.h).
 *
 * Three places have a menu: the desktop (empty part), a desktop icon, and MiniFiles (a file or folder row, or the empty part of its list).
 * They look like the Windows 95 ones. An item is only live when the thing it names really exists in MiniWin: Open, Cut/Copy/Paste, Delete,
 * Rename, New Folder, Refresh, the View choices (MiniFiles); Open, New > Shortcut / Text Document, Properties (desktop). Send To, Add to Zip,
 * Paste Shortcut, Undo Delete, Arrange / Line up Icons, ... are drawn greyed -- there is no feature behind them yet, and a menu that pretended
 * would be worse than one that says so. Needs MiniFiles (minifiles.h), the wizard (apps/startmenu_add.h) and the desktop icons. */

enum { PM_DESKTOP = 1, PM_ICON, PM_FILE_ITEM, PM_FILE_BG, PM_NOTEPAD, PM_PROGRAM, PM_TEXTFIELD, PM_WEB, PM_TERM, PM_SETTING };
enum { PMI_NONE = 0, PMI_OPEN, PMI_NEW_NOTE, PMI_NEW_SHORTCUT, PMI_PROPS_DISPLAY,
       PMI_SHORTCUT, PMI_DDELETE, PMI_DRENAME, PMI_EMPTY, PMI_RESTORE, PMI_FNEWLNK, PMI_DESKLINK, PMI_FCUT, PMI_FCOPY, PMI_FPASTE, PMI_FDELETE, PMI_FRENAME, PMI_FNEWFOLDER, PMI_FREFRESH, PMI_FVIEW_FOLDERS, PMI_FVIEW_DISKS, PMI_FSORT0 = 40 /* +0..3 */,
       PMI_NUNDO = 50, PMI_NCUT, PMI_NCOPY, PMI_NPASTE, PMI_NDELETE, PMI_NSELALL,
       PMI_TCUT = 60, PMI_TCOPY, PMI_TPASTE, PMI_TDELETE, PMI_TSELALL,
       PMI_WOPEN = 70, PMI_WCOPYLINK, PMI_WBACK, PMI_WFORWARD, PMI_WREFRESH, PMI_WHOME,
       PMI_SCOPYALL = 80, PMI_SPASTE, PMI_SCLEAR,                          /* MiniShell's output */
       PMI_COPEN = 90, PMI_FNTOPEN, PMI_FNTUSE, PMI_FNTINSTALL };           /* Control Panel: an icon, a font, the Fonts folder */   /* MiniWeb's page */      /* the one-line text fields (ui/textfield.h) */

enum { TFT_NONE = 0, TFT_WEB, TFT_TERM, TFT_SAVEAS, TFT_FILES };

void pm_run(int kind, int arg, int id);

/* items: entries separated by '\n'; leading '-' = a separator above, '!' = greyed, '*' = bold. (x, y) is in the program window's drawing area. Waits like
 * present(): the desktop runs on while the menu is open. Returns the chosen entry's index, or -1. */
int mwp_sys_menu_popup(int x, int y, const char *items);

void pm_context_at(int px, int py);

const char *pm_new_notepad(void);                  /* a new Notepad window; the status line to show */

#endif
