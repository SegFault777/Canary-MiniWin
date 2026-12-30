/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_OPENWITH_H
#define MW_APPS_OPENWITH_H
#include "ui/ctxmenu.h"

/* apps/openwith.h -- "Open With" (1.1-alpha-15-ak). A file can be opened with Notepad or with any program of /progs (which gets the path as its
 * argument, `run NAME <path>`). The submenu also searches mwpm for more programs, and "Choose another app..." is a window whose tick box keeps the
 * choice for that kind of file in /etc/OPENWITH.cfg ("<ext> <app>" per line). */

#define OW_ID      1000                 /* menu ids: OW_ID + k = the k-th app of the submenu as it was last built */
#define OW_SEARCH  1090
#define OW_CHOOSE  1091

int  openwith_applies(const char *path);                              /* 0 for folders, programs and shortcuts */
const pm_item_t *openwith_menu(const char *path, int *n);             /* builds the submenu for this file */
void openwith_menu_run(int id);                                        /* an entry of that submenu */
int  openwith_default(const char *path);                               /* opens with the remembered app; 0 = there is none */
const char *openwith_run(const char *path, const char *app);          /* app = "NOTEPAD" or a program; 0 = opened */

#endif
