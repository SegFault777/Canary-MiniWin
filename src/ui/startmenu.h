/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_STARTMENU_H
#define MW_UI_STARTMENU_H
#include "drivers/console/vga.h"
#include "kernel/types.h"
#include "ui/taskbar_metrics.h"
#include "ui/theme.h"

/* ui/startmenu.h -- the Start menu and its power submenu.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * Start Menu -- pops up above the AM button, Windows-95-style: a dark
 * vertical banner strip down the left side, a short list of items on
 * the right, and a power icon pinned to the bottom behind a divider,
 * which cascades into a small Shut Down / Restart flyout instead of
 * doing anything on its own -- because even a two-app OS deserves a
 * proper "are you sure" ceremony before it turns itself off.
 * ============================================================ */
#define STARTMENU_BANNER_W  18
#define STARTMENU_W         178   /* fits "MiniFiles.mwp" (13 glyphs @ FONT_CELL) plus banner + margin */
#define STARTMENU_H         155
#define STARTMENU_ITEM_H    17
#define STARTMENU_ITEMS     7   /* 0=Notepad.mwp, 1=Setting.mwp, 2=MiniWeb.mwp, 3=MiniShell.mwp, 4=MiniFiles.mwp, 5=Programs >, 6=power */
#define STARTMENU_PROGRAMS_IDX 5
#define STARTMENU_POWER_IDX (STARTMENU_ITEMS - 1)

static inline int start_menu_x(void) { return STARTBTN_X; }
static inline int start_menu_y(void) { return TASKBAR_Y - STARTMENU_H; }

/* Notepad/Setting are grouped near the top; the power item sits glued
 * to the bottom edge behind its own divider, exactly like the real
 * thing -- no matter how few programs you have installed, it never
 * moves. */
static inline int start_menu_item_y(int idx) {
    if (idx == STARTMENU_ITEMS - 1)
        return start_menu_y() + STARTMENU_H - STARTMENU_ITEM_H - 4;
    return start_menu_y() + 6 + idx * STARTMENU_ITEM_H;
}

int start_menu_item_hit(int px, int py, int idx);

/* Whether the Shut Down / Restart flyout is showing. Only ever true
 * while start_menu_open is also true -- it's a cascade OFF the Start
 * Menu, not a thing that can exist on its own. */
extern int power_menu_open;

#define POWERMENU_W       116  /* fits "SHUT DOWN" (9 glyphs @ FONT_CELL) plus margin */
#define POWERMENU_ITEM_H  17
#define POWERMENU_ITEMS   2   /* 0=Shut Down, 1=Restart */
#define POWERMENU_H       (POWERMENU_ITEMS * POWERMENU_ITEM_H + 8)

/* Cascades off the right edge of the Start Menu, biased toward the
 * bottom (flush with the taskbar) rather than centered -- it's growing
 * out of the power item, which is itself pinned to the Start Menu's
 * bottom edge. */
static inline int power_menu_x(void) { return start_menu_x() + STARTMENU_W; }
static inline int power_menu_y(void) { return TASKBAR_Y - POWERMENU_H; }

static inline int power_menu_item_y(int idx) { return power_menu_y() + 3 + idx * POWERMENU_ITEM_H; }

int power_menu_item_hit(int px, int py, int idx);

/* ================================================================ the Programs flyouts (1.1-alpha-14)
 * "Programs >" opens a flyout that lists /home/start on the root volume: sub-folders (which open the next flyout to the right, two levels
 * of folders at most) and shortcuts (NAME.lnk files, or .lnk, shown without the extension). A shortcut is a tiny text file -- "app:NOTEPAD"
 * or "prog:HELLO.mwp" -- made by the "Add..." wizard at the bottom of the first flyout (apps/startmenu_add.h), which also creates
 * the folders. The lists are read when a flyout opens, not every frame (the disk is slow). Like the power flyout they open on a click. */
#define SM_FLY_W    138
#define SM_MAXE     14
#define SM_LEVELS   3
typedef struct { char name[34]; u8 dir; } sm_ent_t;
extern sm_ent_t (*sm_ent)[SM_MAXE];

extern int  sm_depth;
extern char sm_target[112];

void sm_open(void);

/* 0 = the click was not on a flyout; 1 = handled (the menu stays open); 2 = a shortcut was chosen (sm_target); 3 = "Add..." */
int sm_click(int mx, int my);

void draw_start_menu(int mx, int my);

#endif
