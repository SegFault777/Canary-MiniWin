/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_SHELL_PROMPT_H
#define MW_APPS_SHELL_PROMPT_H
#include "kernel/types.h"

/* apps/shell_prompt.h -- the text of MiniShell's prompt, user@pc:directory$ (1.1-alpha-15-r), with nothing but the text in it so that the host tests can run it
 * (the colours and the drawing are in apps/terminal.c, the account and the directory come from shell_fs.c).
 *
 *     guest@Home-PC:/mnt$       a user, on the PC called Home-PC, in /mnt
 *     root@Home-PC:/home/docs#  root
 *
 * A directory longer than PROMPT_DIR_MAX bytes keeps its END, which is the part that says where you are ("...x/y/z/a/b/c"); the cut never lands inside a Hangul
 * syllable. prompt_compose() also says where the pieces are -- the first *n1 bytes are "user@pc", then one ':' , then *n2 bytes of directory, then "$ " or "# " --
 * so that the terminal can paint them in their colours. Needs types.h only. */
#define PROMPT_DIR_MAX 24
#define PROMPT_MAX     96          /* a buffer for any prompt: user (20) + @ + PC (16) + : + directory (24 + ...) + "$ " */

/* Writes the prompt into out (cap bytes, always ends with a NUL; what does not fit is cut). Returns its length in bytes. */
u32 prompt_compose(char *out, u32 cap, const char *user, const char *host, const char *dir, int root, int *n1, int *n2);

/* A PC name: 1 to max letters, digits, '-' or '_', and not starting with '-' (it is shown in the prompt and kept in SYSTEM.CFG: nothing that could be taken for ':' or '@'). */
int prompt_host_ok(const char *s, u32 max);

#endif
