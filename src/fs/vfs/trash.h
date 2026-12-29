/* SPDX-License-Identifier: GPL-3.0-only */
/* trash.h -- the Trash Can is the folder /trash on the root volume (1.1-alpha-15-aj). Deleting from the desktop or MiniFiles MOVES a thing there and notes where it came
 * from in /var/TRASH.IDX; "Restore" moves it back; deleting inside /trash is for good. MiniShell's `rm` and programs still delete at once, as Unix does. */
#ifndef MW_FS_TRASH_H
#define MW_FS_TRASH_H
#include "fs/vfs/vfs.h"

#define TRASH_DIR   "/trash"
#define TRASH_INDEX "/var/TRASH.IDX"

int trash_under(const char *abs);                 /* 1 = this canonical path lies INSIDE /trash */
/* Moves `path` into the Trash Can, under the caller's rights. MWFS_E_XDEV = it is on another volume (there is no Trash Can there: delete it for good). */
int trash_put(const char *path);
int trash_restore(const char *leaf);              /* /trash/<leaf> back to where it was (a number is added if the name is taken); MWFS_E_NOENT = no record */
int trash_purge(const char *leaf);                /* /trash/<leaf> and all inside it, for good */
int trash_empty(void);
int trash_is_empty(void);

#endif
