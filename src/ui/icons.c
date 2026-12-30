/* SPDX-License-Identifier: GPL-3.0-only */
/* icons.c -- the definitions of ui/icons.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "ui/icons.h"
#include "ui/desktop_color.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/console/vga.h"
#include "drivers/storage/live.h"
#include "fs/mwfs/fs.h"
#include "gfx/font/font.h"
#include "kernel/types.h"
#include "ui/widgets.h"

static const char *const icon_cache_names[ICONC_COUNT] = { "NOTEPAD", "SETTING", "WEB", "DOC", "TERMINAL", "FILEMANAGER", "PROGRAM", "DOWNLOAD_AND_INSTALL", "TRASHCAN" };

u8  icon_cache_ok[ICONC_COUNT];

void icon_cache_init(void) {
    u8 *raw = (u8 *)MW_BSSX_ICONRAW;                 /* (evicted from .bss: memmap.h) */
    for (int i = 0; i < ICONC_COUNT; i++) {
        icon_cache_ok[i] = 0;
        int slot = icon_find_by_name(icon_cache_names[i]);
        if (slot < 0) continue;
        if (!icon_load_slot(slot, 1, raw)) continue;
        for (int k = 0; k < 32 * 32; k++) {
            u32 r = raw[k * 4 + 0], g = raw[k * 4 + 1], b = raw[k * 4 + 2], a = raw[k * 4 + 3];
            icon_cache[i][k] = (a << 24) | (r << 16) | (g << 8) | b;
        }
        icon_cache_ok[i] = 1;
    }
}

/* Alpha-blends one cached icon onto the backbuffer at (x,y), clipped to
 * the screen. Alpha 0 skips the pixel, 255 overwrites it, anything in
 * between mixes with whatever's already there (the icons have soft
 * antialiased edges, so this matters). */
/* A 32x32 icon from any 0xAARRGGBB buffer (a program's own icon, mwp_meta.h) over whatever is behind it. */
void blit_rgba32(int x, int y, const u32 *src) {
    for (int j = 0; j < 32; j++) {
        int py = y + j;
        if (py < bb_cy0 || py >= bb_cy1 || py < 0 || py >= VGA_HEIGHT) continue;
        for (int i = 0; i < 32; i++) {
            int px = x + i;
            if (px < bb_cx0 || px >= bb_cx1 || px < 0 || px >= VGA_WIDTH) continue;
            u32 p = src[j * 32 + i];
            u32 a = p >> 24;
            if (a == 0) continue;
            u32 *dst = &backbuf[py * VGA_WIDTH + px];
            if (a == 255) { *dst = p & 0x00FFFFFFu; continue; }
            u32 d = *dst;
            u32 r = (((p >> 16) & 0xFF) * a + ((d >> 16) & 0xFF) * (255 - a)) / 255;
            u32 g = (((p >> 8) & 0xFF) * a + ((d >> 8) & 0xFF) * (255 - a)) / 255;
            u32 b = ((p & 0xFF) * a + (d & 0xFF) * (255 - a)) / 255;
            *dst = (r << 16) | (g << 8) | b;
        }
    }
}

void blit_icon32(int x, int y, int idx) {
    if (idx < 0 || idx >= ICONC_COUNT || !icon_cache_ok[idx]) {
        ui_panel(x, y, 32, 32, 0);
        return;
    }
    blit_rgba32(x, y, icon_cache[idx]);
}

/* One desktop icon: bitmap glyph centered in its slot, two label lines
 * (name, then extension) centered underneath. */
static void draw_icon_with_label(int slot_x, int y, int idx, const char *line1, int n1, const char *line2, int n2) {
    blit_icon32(slot_x + (ICON_SLOT_W - ICON_GLYPH_W) / 2, y, idx);
    (void)n1; (void)n2;
    font_draw_k(slot_x + (ICON_SLOT_W - font_width_k(line1)) / 2, y + ICON_GLYPH_H + 4, line1, desktop_fg);
    font_draw_k(slot_x + (ICON_SLOT_W - font_width_k(line2)) / 2, y + ICON_GLYPH_H + 4 + FONT_CELL + 1, line2, desktop_fg);
}

void draw_desktop_icon(void) {
    draw_icon_with_label(ICON_X, ICON_Y, ICONC_NOTEPAD, "NOTEPAD", 7, ".mwp", 4);
}

void draw_desktop_icon2(void) {
    draw_icon_with_label(ICON2_X, ICON2_Y, ICONC_SETTING, "SETTING", 7, ".mwp", 4);
}

void draw_desktop_icon3(void) {
    draw_icon_with_label(ICON3_X, ICON3_Y, ICONC_WEB, "MINIWEB", 7, ".mwp", 4);
}

void draw_desktop_icon4(void) {
    draw_icon_with_label(ICON4_X, ICON4_Y, ICONC_TERM, "MINISHELL", 9, ".mwp", 4);
}

void draw_desktop_icon5(void) {
    draw_icon_with_label(ICON5_X, ICON5_Y, ICONC_FILES, "MINIFILES", 9, ".mwp", 4);
}

/* INSTALL.mwp -- only on a live disc (live_boot): bottom right. Double-click opens the installer window (apps/installer.h). */
void draw_desktop_icon_install(void) {
    if (!live_boot) return;
    draw_icon_with_label(ICONI_X, ICONI_Y, ICONC_INSTALL, "INSTALL", 7, ".mwp", 4);
}

