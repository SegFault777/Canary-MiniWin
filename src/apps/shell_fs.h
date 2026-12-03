/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHELL_FS_H
#define SHELL_FS_H
#include "kernel/types.h"

/* shell_fs.h -- MiniShell's file commands: pwd cd ls mkdir touch cat cp mv rm -- Unix names first, with the Windows ones (dir md type copy move del) and MiniWin's own
 * (where go look dig new dup) as aliases; the dispatcher in terminal.h maps them. Deliberately NOT aliased to anything invented: the
 * two that can destroy data (rm) or are easy to mix up (mv), because a surprising name is the last thing you want next to a delete. They work on the namespace of vfs.h:
 * "/" is the root volume, "/mnt/<id>" any mounted volume, paths are absolute or relative to the current directory (which is
 * also what the prompt shows). Included by terminal.h, after its output helpers. */

void term_fs_err(const char *what, int e);

/* The prompt: the current directory, then "~# " for root or "~$ " for a user -- "/home/docs~# ", "/mnt/ide200/photos~$ ". A long path keeps
 * its END ("...x/y/z/a/b/c~# "), which is the part that says where you are. While a password is being asked for, the prompt says what
 * is wanted instead. */
void term_prompt_str(char *out, u32 cap);

void term_cmd_where(void);
void term_cmd_go(const char *arg);

void term_cmd_look(const char *arg);

void term_cmd_dig(const char *arg);
void term_cmd_zap(const char *arg);
void term_cmd_new(const char *arg);
void term_cmd_dup(const char *a, const char *b);
void term_cmd_ship(const char *a, const char *b);

#define term_cat_buf ((char *)MW_BSSX_CAT)   /* FS_MAX_FILE_BYTES + 1 bytes, evicted from .bss (memmap.h) */
void term_cmd_cat(const char *arg);
#endif
