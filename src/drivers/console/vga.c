/* SPDX-License-Identifier: GPL-3.0-only */
/* vga.c -- the definitions of drivers/console/vga.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/console/vga.h"
#include "arch/i386/cpu/io.h"
#include "kernel/types.h"

int vga_w = VGA_MAX_W;

int vga_h = VGA_MAX_H;

/* The video mode itself (a real 640x480, 32-bit-per-pixel, direct-color
 * VBE mode -- true color, not a 256-entry palette) is found and set by
 * the bootloader's second stage in real mode -- BIOS calls fundamentally
 * can't be made from protected mode without extra VM86/real-mode-shim
 * machinery this kernel doesn't have, so mode-setting has to happen
 * before src/arch/i386/boot/stage2.asm ever switches to protected mode. Unlike the
 * old approach (a hardcoded VESA mode NUMBER for 640x400x8bpp, which
 * happens to be a stable convention only at that specific resolution/
 * depth), there's no equivalent stable number for a 32bpp truecolor
 * mode -- different VBE implementations assign it differently -- so
 * stage 2 actually walks the BIOS's own mode list looking for one that
 * matches, and leaves whichever mode it found sitting in the Mode Info
 * Block at physical address 0x9000 for the kernel to read here.
 *
 * PhysBasePtr (the LFB's physical base address) lives 40 bytes into
 * that block, BytesPerScanLine (the real hardware's row pitch, which
 * isn't guaranteed to equal VGA_WIDTH*4) at offset 16, and the
 * Red/Green/BlueFieldPosition bytes (how far to shift each 8-bit color
 * component into the final 32-bit pixel value) at offsets 32/34/36.
 * Since this kernel runs with paging disabled, "read a physical
 * address" is just "dereference a pointer" -- no mapping step needed. */
u8 *vga_lfb_ptr = 0;

u32 vga_pitch = 0;

/* 1.1-alpha-14: the COLOUR DEPTH is a run-time value too. src/arch/i386/boot/stage2.asm tries 32 bits per pixel first, then 24, 16 (65536 colours) and 256 colours
 * (never fewer). Everything the kernel draws goes into a 32-bit 0x00RRGGBB back buffer; vga_present() converts to what the hardware has.
 * vga_*_shift / vga_*_size are the HARDWARE's channel positions and widths from the mode info block (offsets 31..36). */
u8  vga_bpp = 32;

u8 vga_red_shift = 16;

u8 vga_green_shift = 8;

u8 vga_blue_shift = 0;

u8 vga_red_size = 8;

u8 vga_green_size = 8;

u8 vga_blue_size = 8;

static void vga_setup_palette(void) {
    static const u32 base16[16] = { 0x000000, 0x0000AA, 0x00AA00, 0x00AAAA, 0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
                                    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF, 0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF };
    u8 pal[256][3];
    for (int i = 0; i < 16; i++) { pal[i][0] = (u8)(base16[i] >> 16); pal[i][1] = (u8)(base16[i] >> 8); pal[i][2] = (u8)base16[i]; }
    for (int i = 0; i < 216; i++) { pal[16 + i][0] = (u8)((i / 36) * 51); pal[16 + i][1] = (u8)(((i / 6) % 6) * 51); pal[16 + i][2] = (u8)((i % 6) * 51); }
    for (int i = 0; i < 24; i++) { u8 v = (u8)(8 + i * 10); pal[232 + i][0] = v; pal[232 + i][1] = v; pal[232 + i][2] = v; }
    outb(0x3C6, 0xFF);
    outb(0x3C8, 0);
    for (int i = 0; i < 256; i++) { outb(0x3C9, (u8)(pal[i][0] >> 2)); outb(0x3C9, (u8)(pal[i][1] >> 2)); outb(0x3C9, (u8)(pal[i][2] >> 2)); }
    for (int k = 0; k < 4096; k++) {
        int r = (k >> 8) * 17, g = ((k >> 4) & 15) * 17, b = (k & 15) * 17, best = 0; u32 bd = 0xFFFFFFFFu;
        for (int i = 0; i < 256; i++) {
            int dr = r - pal[i][0], dg = g - pal[i][1], db = b - pal[i][2];
            u32 d = (u32)(dr * dr + dg * dg + db * db);
            if (d < bd) { bd = d; best = i; }
        }
        vga_lut[k] = (u8)best;
    }
}

void vga_init_display(void) {
    {   /* the mode the loader set: XResolution / YResolution of the VBE mode info block it left at 0x9000 */
        int xr = *(u16 *)(unsigned long)(MW_BIOS_VBE + 18), yr = *(u16 *)(unsigned long)(MW_BIOS_VBE + 20);
        if (xr >= 320 && xr <= VGA_MAX_W && yr >= 200 && yr <= VGA_MAX_H) { vga_w = xr; vga_h = yr; }   /* 320x200, 640x480 or 854x480 */
    }
    vga_lfb_ptr = *(u8 **)(unsigned long)(MW_BIOS_VBE + 40);
    vga_pitch = *(u32 *)(unsigned long)(MW_BIOS_VBE + 16) & 0xFFFF; /* field is a u16; masked
                                                 * defensively in case
                                                 * whatever garbage sits
                                                 * past it in the block
                                                 * ever got misread as
                                                 * part of a wider access */
    if (vga_pitch == 0) vga_pitch = (u32)VGA_WIDTH * 4; /* paranoia fallback, shouldn't trigger */    /* (a mode of fewer bytes per pixel simply has a smaller pitch: vga_present() uses the real one) */
    vga_bpp = *(u8 *)(unsigned long)(MW_BIOS_VBE + 25);
    if (vga_bpp != 24 && vga_bpp != 16 && vga_bpp != 8) vga_bpp = 32;
    vga_red_size    = *(u8 *)(unsigned long)(MW_BIOS_VBE + 31);
    vga_red_shift   = *(u8 *)(unsigned long)(MW_BIOS_VBE + 32);
    vga_green_size  = *(u8 *)(unsigned long)(MW_BIOS_VBE + 33);
    vga_green_shift = *(u8 *)(unsigned long)(MW_BIOS_VBE + 34);
    vga_blue_size   = *(u8 *)(unsigned long)(MW_BIOS_VBE + 35);
    vga_blue_shift  = *(u8 *)(unsigned long)(MW_BIOS_VBE + 36);
    if (vga_bpp == 32 || vga_bpp == 24) { if (!vga_red_size) vga_red_size = 8; if (!vga_green_size) vga_green_size = 8; if (!vga_blue_size) vga_blue_size = 8; }
    if (vga_bpp == 16 && (!vga_red_size || !vga_green_size || !vga_blue_size)) { vga_red_size = 5; vga_red_shift = 11; vga_green_size = 6; vga_green_shift = 5; vga_blue_size = 5; vga_blue_shift = 0; }
    if (vga_bpp == 8) vga_setup_palette();
}

u32 *mw_bb_ptr = (u32 *)VGA_BACKBUF_PHYS_ADDR;

/* 1.1-alpha-14: a CLIP RECTANGLE for everything drawn into the back buffer (pixels, rectangles, the icon blits). It is the whole screen
 * until a window sets it around its content (bb_clip_set) -- a window dragged to its smallest height used to draw its icon names and
 * lines straight over the desktop below it -- and the window clears it again (bb_clip_off) before drawing anything that may leave its
 * rectangle (menus, dialogs). Limits are exclusive. */
int bb_cx0 = 0;

int bb_cy0 = 0;

int bb_cx1 = 4096;

int bb_cy1 = 4096;

void bb_fillrect(int x, int y, int w, int h, u32 color) {
    if (x < bb_cx0) { w -= bb_cx0 - x; x = bb_cx0; }
    if (y < bb_cy0) { h -= bb_cy0 - y; y = bb_cy0; }
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > bb_cx1) w = bb_cx1 - x;
    if (y + h > bb_cy1) h = bb_cy1 - y;
    if (x + w > VGA_WIDTH)  w = VGA_WIDTH - x;
    if (y + h > VGA_HEIGHT) h = VGA_HEIGHT - y;
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) {
        u32 *row = &backbuf[(y + j) * VGA_WIDTH + x];
        for (int i = 0; i < w; i++) row[i] = color;
    }
}

void vga_present(void) {
    /* Row-by-row since the hardware's scanline pitch (vga_pitch, in BYTES) is whatever the BIOS reported; the back buffer itself is tightly packed
     * 0x00RRGGBB. The usual case -- 32 bits in the standard red-16 / green-8 / blue-0 order -- is a plain copy; the other depths are converted
     * pixel by pixel (24: three bytes, 16: the hardware's 5-6-5 fields, 8: the nearest palette entry through vga_lut). */
    if (vga_bpp == 32 && vga_red_shift == 16 && vga_green_shift == 8 && vga_blue_shift == 0 && vga_red_size == 8 && vga_green_size == 8 && vga_blue_size == 8) {
        u32 pixels_per_row = vga_pitch / 4;
        for (int y = 0; y < VGA_HEIGHT; y++) {
            const u32 *src = &MW_REAL_BACKBUF[(u32)y * VGA_WIDTH];
            u32 *dst = (u32 *)(VGA_MEMORY + (u32)y * vga_pitch);
            for (u32 i = 0; i < pixels_per_row && i < (u32)VGA_WIDTH; i++) dst[i] = src[i];
        }
        return;
    }
    for (int y = 0; y < VGA_HEIGHT; y++) {
        const u32 *src = &MW_REAL_BACKBUF[(u32)y * VGA_WIDTH];
        u8 *dst = VGA_MEMORY + (u32)y * vga_pitch;
        if (vga_bpp == 8) { for (int i = 0; i < VGA_WIDTH; i++) dst[i] = vga_idx8(src[i]); }
        else if (vga_bpp == 16) { u16 *d = (u16 *)dst; for (int i = 0; i < VGA_WIDTH; i++) d[i] = (u16)vga_hw_pack(src[i]); }
        else if (vga_bpp == 24) { for (int i = 0; i < VGA_WIDTH; i++) { u32 v = vga_hw_pack(src[i]); dst[i * 3] = (u8)v; dst[i * 3 + 1] = (u8)(v >> 8); dst[i * 3 + 2] = (u8)(v >> 16); } }
        else { u32 *d = (u32 *)dst; for (int i = 0; i < VGA_WIDTH; i++) d[i] = vga_hw_pack(src[i]); }
    }
}

