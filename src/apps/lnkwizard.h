/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_LNKWIZARD_H
#define MW_APPS_LNKWIZARD_H

/* apps/lnkwizard.h -- the "Create Shortcut" wizard of New > Shortcut (1.1-alpha-15-ak), after the Windows 95 one: step 1 takes a command line
 * (a path, a program's name or a MiniShell command; Browse... picks a path), step 2 the shortcut's name. The shortcut is made in `dir`. */

const char *lnkwizard_open(const char *dir);       /* 0 = started, otherwise a sentence for the status line */

#endif
