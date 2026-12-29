/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_ICONS_H
#define MW_UI_ICONS_H
#include "kernel/types.h"

/* ui/icons.h -- the desktop icon grid, the 32x32 icon cache, and the five app launcher icons.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * Desktop icon
 * ============================================================ */
/* Both desktop icons sit in equal-width "slots" -- the icon glyph and
 * each line of its label are centered within the slot independently,
 * so a wide label (like "NOTEPAD", wider than the 22px icon above it)
 * overflows the same amount on both sides instead of trailing off to
 * one side the way raw left-aligned coordinates used to.
 *
 * ICON_SLOT_W is sized off the widest label line this UI actually
 * draws in a slot: "NOTEPAD" and "SETTING" are both 7 characters, and
 * at FONT_CELL=11 that's 77px. 88px gives that a comfortable ~11px of
 * breathing room on each side without wasting desktop space -- this
 * used to be a tighter 60px back when the font was 8px wide (7*8=56,
 * so the old slot barely fit its own label either; it never had real
 * headroom, it just happened to be small enough that nobody noticed). */
#define ICON_SLOT_W 88
#define ICON_GLYPH_W 32   /* real 32x32 bitmap icons now (see icon cache below) */
#define ICON_GLYPH_H 32

#define ICON_X   6
#define ICON_Y   8
#define ICON_W   ICON_SLOT_W

/* The desktop grid. EVERY desktop icon -- the five built-in apps, then documents, then program shortcuts (desktop_files.h) --
 * sits in one vertical list at a constant pitch (ICON_H): top to bottom from ICON_Y, and when the next cell would end below
 * DESK_BOTTOM_Y it starts at the top of the column to the RIGHT. Cell n (0-based) is at (DESK_CELL_X(n), DESK_CELL_Y(n)).
 * The columns are 10px wider than an icon slot, which is what the old horizontal row used: "MINIFILES" is a glyph wider than
 * the slot and spills into that gap. */
#define DESK_BOTTOM_Y     (VGA_HEIGHT - 48)                    /* a cell must end above this (status line + taskbar) */
#define DESK_COL_W        (ICON_SLOT_W + 10)
#define DESK_PER_COLUMN   ((DESK_BOTTOM_Y - ICON_Y) / ICON_H)
#define DESK_CELL_X(n)    (ICON_X + ((n) / DESK_PER_COLUMN) * DESK_COL_W)
#define DESK_CELL_Y(n)    (ICON_Y + ((n) % DESK_PER_COLUMN) * ICON_H)
/* 1.1-alpha-13: on a LIVE disc the INSTALL icon sits in the bottom RIGHT corner (draw_desktop_icon_install()), the same row as the last
 * cell of the first column -- far from the grid, which fills from the top left, so nothing in it has to make room. On an installed
 * disk (live_boot == 0, src/drivers/storage/live.h) it is not drawn and not clickable: the installed system has no installer icon. */
#define ICONI_X           (VGA_WIDTH - ICON_SLOT_W - ICON_X)
#define ICONI_Y           (DESK_BOTTOM_Y - ICON_H)
#define DESK_BUILTIN_COUNT 5                                   /* NOTEPAD, SETTING, WEB, TERMINAL, MINIFILES */
#define ICON_H   (ICON_GLYPH_H + 4 + FONT_CELL + 1 + FONT_CELL)   /* glyph + gap + two label lines of the system font (59 with the 11-pixel face) */

/* ------------------------------------------------------------
 * Icon cache: the 32x32 bitmap icons installed on disk by
 * tools/install_icons.py (src/fs/mwfs/fs.h's icon catalog), decoded once at
 * boot into 0xAARRGGBB words so drawing one is a plain memory blit
 * instead of eight ATA sector reads per frame. The on-disk bytes are
 * R,G,B,A; the backbuffer wants 0x00RRGGBB, so the decode step is the
 * one place that byte-order mismatch fs.h warned about gets settled.
 * A missing icon (say, an os-image.img built without running
 * install_icons.py) just draws a gray placeholder box instead of
 * crashing -- the desktop stays usable, merely uglier.
 * ------------------------------------------------------------ */
#define ICONC_NOTEPAD 0
#define ICONC_SETTING 1
#define ICONC_WEB     2
#define ICONC_DOC     3
#define ICONC_TERM    4
#define ICONC_FILES   5
#define ICONC_PROG    6          /* the program shortcut glyph (the pack's "Program") */
#define ICONC_INSTALL 7          /* the live disc's INSTALL icon (the pack's "Download_and_install") */
#define ICONC_TRASH   8          /* the Trash Can */
#define ICONC_COUNT   9

/* 32KB: lives in memmap.h's MISC area, not .bss (always filled by icon_cache_init() before it is read) */
#define icon_cache ((u32 (*)[32 * 32])MW_ICON_CACHE_ADDR)
extern u8  icon_cache_ok[ICONC_COUNT];

void icon_cache_init(void);

/* Alpha-blends one cached icon onto the backbuffer at (x,y), clipped to
 * the screen. Alpha 0 skips the pixel, 255 overwrites it, anything in
 * between mixes with whatever's already there (the icons have soft
 * antialiased edges, so this matters). */
/* A 32x32 icon from any 0xAARRGGBB buffer (a program's own icon, mwp_meta.h) over whatever is behind it. */
void blit_rgba32(int x, int y, const u32 *src);
void blit_icon32(int x, int y, int idx);

void draw_desktop_icon(void);

/* SETTING.MWP -- the second cell of the desktop grid, under NOTEPAD.MWP.
 * Double-clicking opens the real SYSTEM settings window (Language, IME)
 * defined further down, right alongside Notepad's own window code. */
#define ICON2_X  DESK_CELL_X(1)
#define ICON2_Y  DESK_CELL_Y(1)
#define ICON2_W  ICON_SLOT_W
#define ICON2_H  ICON_H

void draw_desktop_icon2(void);

/* MINIWEB.MWP -- the third cell. Double-clicking opens
 * MiniWeb, the small HTTP client browser built on src/net/http/http.h and
 * src/net/tcp/tcp.h -- this OS's actual "layer above the network stack,"
 * not just a diagnostic harness proving the stack works. */
#define ICON3_X  DESK_CELL_X(2)
#define ICON3_Y  DESK_CELL_Y(2)
#define ICON3_W  ICON_SLOT_W
#define ICON3_H  ICON_H

void draw_desktop_icon3(void);

/* MINISHELL.MWP -- the fourth cell (it used to be
 * reachable from the Start Menu only, because Terminal.png hadn't been
 * supplied yet). Double-click opens the command-line window. */
#define ICON4_X  DESK_CELL_X(3)
#define ICON4_Y  DESK_CELL_Y(3)
#define ICON4_W  ICON_SLOT_W
#define ICON4_H  ICON_H

void draw_desktop_icon4(void);

/* MINIFILES.MWP -- the fifth cell (the file manager). Double-click opens it. "MINIFILES" is one glyph wider than the slot; the
 * label simply spills into the 10px column gap on each side, where nothing else draws. */
#define ICON5_X  DESK_CELL_X(4)
#define ICON5_Y  DESK_CELL_Y(4)
#define ICON5_W  ICON_SLOT_W
#define ICON5_H  ICON_H

void draw_desktop_icon5(void);

/* INSTALL.MWP -- only on a live disc (live_boot): bottom right. Double-click opens the installer window (apps/installer.h). */
void draw_desktop_icon_install(void);

/* (TASKBAR_H / TASKBAR_Y come from ui/theme.h) */

#endif
