/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_ICON16_H
#define MW_UI_ICON16_H
#include "drivers/console/vga.h"
#include "kernel/types.h"

/* ui/icon16.h -- the small icons (16x16) every part of the UI shares: folder tree and file lists, window title bars, taskbar
 * pills, the Start menu, dialogs. Before alpha-10 only MiniFiles had four of them in a private cache; now there is one cache
 * (memmap.h: MW_ICON16_ADDR, 36 slots) and one way to ask for an icon.
 *
 * HOW IT WORKS: IC_* names an icon; ic16_names[] says which catalog entry (tools/install_icons.py, upper-cased file stem) it
 * is. The first time an icon is drawn it is read from the catalog (one name lookup + 2 sectors) and converted from the
 * catalog's RGBA bytes to 0xAARRGGBB; after that drawing it is a memory copy. A catalog entry that is missing (an image
 * built without the icon pack) is remembered as missing and simply draws nothing -- the caller's layout does not change,
 * there is just an empty 16x16 box.
 *
 * Two sizes come from the same bitmap: ic16_blit() draws it as is; ic16_blit12() shrinks it to 12x12 with a bilinear
 * filter, because a title bar is 15 pixels tall and a taskbar pill 14 -- a 16 pixel icon does not fit in either, and a
 * second set of 12x12 artwork would be a second thing to keep in step with the first.
 * Requires: vga.h (backbuf), fs.h (the icon catalog). Drawing never loads more than one icon per call. */

enum {
    IC_DOC, IC_PROG, IC_FOLDER, IC_FOLDER_OPEN, IC_PC, IC_DRIVE, IC_IDE, IC_SATA, IC_NVME, IC_SCSI, IC_USB, IC_FLOPPY, IC_CD,
    IC_HTML, IC_CSS, IC_JS, IC_C, IC_ASM, IC_NOTEPAD, IC_SETTING, IC_WEB, IC_TERM, IC_FILES, IC_WARNING, IC_ERROR, IC_HELP,
    IC_POWER, IC_REFRESH, IC_TRASH, IC_SEARCH, IC_SECURITY, IC_EARTH, IC_UNKNOWN, IC_NEXT, IC_UP,
    IC_COPY, IC_CUT, IC_PASTE, IC_PREV, IC_RESTART, IC_MINIWIN,          /* 1.1-alpha-13: the second icon bundle's toolbar and logo icons */
    IC_INSTALL,                                                          /* the installer window (apps/installer.h) */
    IC16_COUNT
};
/* The cache: IC16_CACHE_SLOTS icons of 1 KB each, allocated from the heap by the first icon that is drawn. (Until alpha-12 it was a fixed
 * 36 KB block in memmap.h, MW_ICON16_ADDR, which was full at 35 icons.) */
#define IC16_CACHE_SLOTS 48
typedef char ic16_assert_slots[(IC16_COUNT <= IC16_CACHE_SLOTS) ? 1 : -1];

/* Icons that are not in the catalog: a program's own (packed into its file, mwp_meta.h) and the one a running program set with
 * sys.set_icon. They are ids too, so every caller (task bar, title bar, MiniFiles' rows) draws them with the same two functions. */
#define IC_CUSTOM_BASE 64                       /* IC_CUSTOM_BASE + slot (0..PROG_MAX_SLOTS-1): the icon of the program in /progs slot `slot` */
#define IC_RUNTIME     96                       /* the icon the program in the window set at run time */
const u32 *ic16_custom_ptr(int idx);     /* defined in apps/progwin.h: the pixels of a custom id, or 0 */

/* Makes sure icon `idx` is in the cache. 1 = it can be drawn, 0 = no such icon. */
int ic16_ready(int idx);

/* One source pixel over the backbuffer pixel at (px,py): straight alpha, same rules as blit_icon32() in ui/icons.h. */
static inline void ic16_plot(int px, int py, u32 rgb, u32 a) {
    if (a == 0 || px < bb_cx0 || py < bb_cy0 || px >= bb_cx1 || py >= bb_cy1 || px < 0 || py < 0 || px >= VGA_WIDTH || py >= VGA_HEIGHT) return;
    u32 *dst = &backbuf[py * VGA_WIDTH + px];
    if (a >= 255) { *dst = rgb & 0x00FFFFFFu; return; }
    u32 d = *dst;
    u32 r = (((rgb >> 16) & 0xFF) * a + ((d >> 16) & 0xFF) * (255 - a)) / 255;
    u32 g = (((rgb >> 8) & 0xFF) * a + ((d >> 8) & 0xFF) * (255 - a)) / 255;
    u32 b = ((rgb & 0xFF) * a + (d & 0xFF) * (255 - a)) / 255;
    *dst = (r << 16) | (g << 8) | b;
}

/* The icon at its real size, top-left at (x,y). */
void ic16_blit(int x, int y, int idx);

/* The icon shrunk to 12x12 (bilinear on alpha-weighted colour, so a transparent edge does not turn into a dark fringe).
 * Destination pixel i samples source coordinate (2i+1)*16/24 - 1/2, kept in 8.8 fixed point; the four neighbours get weights
 * that add up to ~256 (w>>8), each scaled by that pixel's alpha. Everything stays below 2^32: 256 x 255 x 255 = 16.6M. */
void ic16_blit12(int x, int y, int idx);

#endif
