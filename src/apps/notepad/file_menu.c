/* SPDX-License-Identifier: GPL-3.0-only */
/* file_menu.c -- the definitions of apps/notepad/file_menu.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/desk.h"
#include "apps/notepad/file_menu.h"
#include "apps/notepad/windows.h"
#include "fs/mwfs/fs.h"
#include "gfx/font/font.h"
#include "kernel/types.h"
#include "kernel/version.h"
#include "lib/string/util.h"
#include "ui/window.h"

/* Whether the Windows-95-style Start Menu is currently popped up. Unlike
 * the File dropdown above (which only exists while Notepad's window is
 * open), this one lives entirely in the taskbar and couldn't care less
 * what Notepad is doing. */
int start_menu_open = 0;

/* Desktop file icons: which of the FS_MAX_FILES slots currently hold a
 * saved file (either saved earlier this session, or found already present
 * at boot -- persistence is real, backed by fs.h/ata.h), and their sizes. */
int desktop_file_exists[FS_MAX_FILES];

u32 desktop_file_len[FS_MAX_FILES];

int  desktop_prog_exists[PROG_MAX_SLOTS];

char desktop_prog_name[PROG_MAX_SLOTS][PROG_NAME_MAXLEN + 1];

/* Re-reads which program slots hold a program (at boot, and after one is deleted). */
void desktop_refresh_programs(void) {
    desk_rescan();                                  /* every caller has just changed, or first read, the volume */
    for (int i = 0; i < PROG_MAX_SLOTS; i++) {
        u32 len = 0;
        desktop_prog_exists[i] = prog_check_slot(i, &len, 0, desktop_prog_name[i]) ? 1 : 0;
        if (!desktop_prog_exists[i]) desktop_prog_name[i][0] = 0;
    }
}

/* Shared status-line message, file scope so helper functions below (save
 * logic, confirm dialog actions) can set it directly. */
const char *status = "MINIWIN " MW_VERSION_UP " - DOUBLE-CLICK NOTEPAD.MWP TO OPEN";

char status_buf[48]; /* scratch space for status messages that embed a filename */

static int file_label_hit(int px, int py) {
    return in_rect(px, py, active_np->win.x + 4, menu_y_pos(), MENU_FILE_LABEL_W, FONT_CELL + 3);
}

static int file_menu_item_hit(int px, int py, int idx) {
    /* idx: 0=Save As, 1=Save, 2=New */
    int x = file_menu_x();
    int y = file_menu_top_y() + idx * FILE_MENU_ITEM_H;
    return in_rect(px, py, x, y, FILE_MENU_W, FILE_MENU_ITEM_H);
}

int confirm_yes_hit(int px, int py) {
    return in_rect(px, py, confirm_yes_x(), confirm_btn_y(), CONFIRM_BTN_W, CONFIRM_BTN_H);
}

int confirm_no_hit(int px, int py) {
    if (active_np->confirm_mode == CONFIRM_INFO) return 0;          /* the Help dialogs have only OK (drawn where Yes is) */
    return in_rect(px, py, confirm_no_x(), confirm_btn_y(), CONFIRM_BTN_W, CONFIRM_BTN_H);
}

