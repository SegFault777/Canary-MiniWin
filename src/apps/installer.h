/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_INSTALLER_H
#define MW_APPS_INSTALLER_H
#include "kernel/types.h"

/* apps/installer.h -- the INSTALL window of the live disc (1.1-alpha-13).
 *
 * WHEN IT EXISTS. Only on a live boot (src/drivers/storage/live.h: live_boot == 1, the OS running from a RAM copy of the disc image). Its desktop icon
 * (INSTALL.MWP, bottom right, ui/icons.h) is drawn only then, and a disk that MiniWin was installed on is not a live disc -- src/drivers/storage/os_inst.h
 * zeroes the LIVE stamp in the boot sector it writes -- so an installed system never shows the icon.
 *
 * WHAT IT DOES. It is a four-step wizard around the engine the terminal's `os-inst <id> i386` already uses (src/drivers/storage/os_inst.h):
 *     1. PICK     the disks and partitions that st_resolve() accepts (the disc and the RAM disk are never offered), the others greyed
 *                 out with the reason; a disk or a partition is a target
 *     2. CONFIRM  what is about to be erased, in words; the YES has to be TYPED (the same rule as the terminal: nothing destructive
 *                 happens on a click)
 *     3. INSTALL  inst_begin() + inst_step() a few sectors per frame, a progress bar (written, then read back and compared)
 *     4. DONE     what happened to the disk's boot sector, and a Restart button -- or, if it failed, which sector and why
 * The engine writes sector 0 LAST, so a window closed or a machine reset half-way leaves a disk that does not look bootable.
 *
 * HOW IT RUNS. Exactly like a program in a window (apps/progwin.h): a coroutine on its own stack that draws into the window's surface
 * and hands the CPU back once per frame with pw_yield(); the title bar, task bar button, minimise / maximise / close, focus and
 * keyboard routing all come from there. pw_launch_fn() starts a function that is part of the kernel instead of a file. While the window
 * owns a running install (inst_gui_owns) the terminal's poll leaves the job alone; if the window is closed in the middle the flag is
 * cleared (pw_free_run) and the terminal's poll simply finishes the install in the background.
 * Needs: apps/progwin.h, sys/power.h, ui/icon16.h, ui/widgets.h, os_inst.h, storage.h, terminal.h (term_fmt_size). */

#define INS_MAX_ROWS 24
#define INS_LINE_H   13

enum { INS_PICK, INS_CONFIRM, INS_RUN, INS_DONE, INS_FAIL };

typedef struct {
    char id[16];          /* "ide100" / "sata102" */
    char text[72];        /* what the list shows: id, size, model */
    int  ok;              /* st_resolve() accepts it */
    int  part;            /* a partition row (indented) */
    int  icon;            /* ui/icon16.h id */
    char why[72];         /* when !ok: the reason */
} ins_row_t;

extern ins_row_t  *ins_rows;

/* Draws `s` word-wrapped into width `w`; returns the y below the last line. */
int ins_wrap(int x, int y, int w, const char *s, u32 col);

/* A labelled button; returns 1 when it was clicked this frame. A disabled one is drawn flat-grey and never fires. */
int ins_button(int x, int y, int w, int h, const char *label, int enabled, int mx, int my, int down, int click);

/* Opens the installer window; 0, or a sentence saying why not (the desktop shows it on the status line). */
const char *installer_open(void);

#endif
