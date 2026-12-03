/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_SETTING_DISPLAY_H
#define MW_APPS_SETTING_DISPLAY_H
#include "apps/notepad/windows.h"
#include "kernel/types.h"

/* apps/setting_display.h -- Display Properties (1.1-alpha-14): two tabs, Background (the desktop colour) and Settings (the screen area), like Windows 95.
 *
 * The screen size is chosen by the BIOS before the kernel runs, so changing it means writing one byte of the boot sector (offset 440: 1 = 320x200,
 * anything else = 640x480, read by src/arch/i386/boot/stage2.asm) and restarting. Bit 7 of that byte means "not confirmed yet": a boot that finds it set shows
 * "Keep this screen size?" with a 15-second countdown -- Yes (or Enter) clears the bit, No (Esc) or the time running out writes 640x480 and restarts.
 * (A screen that stays black still comes back by itself.) If the BIOS has no mode of the asked size, stage 2 boots 640x480 and the question is
 * replaced by a notice. The live disc cannot remember anything, so it cannot change the size.
 * The COLOUR DEPTH is not chosen here: stage 2 takes the best one the BIOS offers (32, 24, 16 bits, else 256 colours; never fewer) and this page only shows it.
 *
 * Built from the shared modules: ui/sheet.h (frame, tabs, OK / Cancel / Apply), ui/controls.h (group, slider, label), ui/listbox.h (the colour list).
 * It must also work AT 320x200 -- that is where a user who picked the small size ends up -- so its minimum size is small. */

/* ---- the size byte in the boot sector ---- */
#define DISP_BYTE_OFF 440
#define DISP_PENDING  0x80

int disp_size_pos(void);

u8 disp_pos_to_byte(int pos);

int disp_write_byte(u8 v);
void disp_black_and_restart(void);

/* ---- "Keep this screen size?" after a restart ---- */
#define DISP_CONFIRM_SECS 15
extern int disp_confirm_open;

extern int disp_unavail;

void disp_keep(void);
void disp_revert(void);

/* Writes the choice into the boot sector. 0 = it could not be written (the live disc): the face still holds until the next restart. */
int fontface_save_pref(void);

/* Once per frame (render_frame): the first call looks at the boot sector; while the question is open, the time runs out here. */
void disp_tick(void);
#define DISP_DLG_W 236
#define DISP_DLG_H 96
static inline int disp_dlg_x(void) { return dlg_ox(DLG_DISP); }          /* "Keep this screen size?" is a window of its own now (ui/dialog.h); its contents start at its corner */
static inline int disp_dlg_y(void) { return dlg_oy(DLG_DISP); }

void disp_confirm_draw(void);
void disp_confirm_mouse(int mx, int my, int clicked);

extern int dp_ask;

void dp_open(void);

/* Two layouts: the BIG one (a page at least DP_BIG_PH high: the usual window) has the monitor picture on top like Windows 95 and the groups below it;
 * the COMPACT one (a 320 x 200 screen leaves a page of ~74 pixels) has no picture and shows the same controls in a tight space. */
#define DP_BIG_PH 258
typedef struct {
    int big;
    int g1x, g1y, g1w, g1h;                   /* the group of the Background tab (compact) / of the Screen area (compact) */
    int lx, ly, lw, lh;                       /* the colour list */
    int pvx, pvy, pvw, pvh;                   /* compact Background: the sample box */
    int sx, sy, sw;                           /* the slider */
    int mx, my, mw, mh;                       /* big: the monitor */
    int pgx, pgy, pgw, pgh;                   /* big Settings: the "Color palette" group */
    int sgx, sgy, sgw, sgh;                   /* big Settings: the "Screen area" group */
} dp_lay_t;

#define DP_ASK_W 252
#define DP_ASK_H 86

void dp_draw(void);
void dp_ask_draw(void);

void dp_fire(int b);
void dp_release(int mx, int my);
void dp_poll_drag(int mx, int left_now);
int dp_click(int mx, int my);
/* Up / Down in the colour list; Left / Right move the slider; Esc closes the question. 1 = used. */
int dp_key(int k);
int dp_wheel(int notches, int mx, int my);

#endif
