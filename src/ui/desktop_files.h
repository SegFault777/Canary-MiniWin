/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_DESKTOP_FILES_H
#define MW_UI_DESKTOP_FILES_H
#include "drivers/console/vga.h"
#include "gfx/font/font.h"
#include "ui/icons.h"

/* ui/desktop_files.h -- the desktop shortcuts for saved documents and installed programs (the cells after the app icons).
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * Desktop shortcuts -- documents and programs, the cells after the five app icons in the desktop grid (icons.h): top to
 * bottom, and when the next one would not fit above the bottom edge, at the top of the column to the RIGHT (like a real desktop).
 * Documents come first (slot order), then programs (slot order). A document opens in Notepad on a double click; a program
 * runs. Labels are two lines like the app icons -- the name (up to 7 glyphs, longer ones are cut with a "~") and its
 * extension -- because the real names are user-chosen now (Notepad's Save As) and no longer the fixed "DOC".."DOC4".
 * ============================================================ */
/* (the grid itself -- DESK_CELL_X/Y, DESK_PER_COLUMN, DESK_BUILTIN_COUNT -- is in icons.h: the five app icons are its first cells.) */

#define DESK_KIND_DOC   0
#define DESK_KIND_PROG  1
/* (desktop_prog_exists[], desktop_prog_name[] and desktop_refresh_programs() live in apps/notepad/file_menu.h, next to
 * desktop_file_exists[], because MiniFiles needs them before this file is included.) */

/* The n-th shortcut (0-based, documents then programs): its kind and slot, or 0 if there is no n-th. */
int desk_item(int n, int *kind, int *slot);
static inline int desk_item_x(int n) { return DESK_CELL_X(DESK_BUILTIN_COUNT + n); }
static inline int desk_item_y(int n) { return DESK_CELL_Y(DESK_BUILTIN_COUNT + n); }

void draw_desktop_file_icons(void);

#endif
