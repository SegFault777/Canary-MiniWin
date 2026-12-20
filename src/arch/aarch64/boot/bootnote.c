/* SPDX-License-Identifier: GPL-3.0-only */
/* bootnote.c (AArch64) -- turns the loader's boot information into the "low memory" notes the drivers read (see include/kernel/bootinfo.h and src/arch/x86_64/boot/handoff.c, which
 * does the same for x86-64 inside the loader): the top of RAM in KB at MW_BIOS_RAMKB, the video mode block at MW_BIOS_VBE, the volume's base sector and id at RAM_BASE + 0x504 / 0x508.
 * Called from kentry.S once the MMU is on. */
#ifdef MW_AARCH64
#include "kernel/bootinfo.h"
#include "arch/i386/mm/memmap.h"

const mw_bootinfo_t *mw_bootinfo;

void a64_boot_note(const mw_bootinfo_t *b) {
    mw_bootinfo = b;
    u64 top = b->ram_top > 0xFFFFF000ull ? 0xFFFFF000ull : b->ram_top;
    *(volatile u32 *)(unsigned long)MW_BIOS_RAMKB = (u32)(top >> 10);
    volatile u8 *v = (volatile u8 *)(unsigned long)MW_BIOS_VBE;
    for (int i = 0; i < 0x100; i++) v[i] = 0;
    *(volatile u16 *)(v + 16) = (u16)b->fb_pitch;
    *(volatile u16 *)(v + 18) = (u16)b->fb_w;
    *(volatile u16 *)(v + 20) = (u16)b->fb_h;
    v[25] = (u8)b->fb_bpp; v[27] = 6;
    v[31] = b->red_size; v[32] = b->red_shift; v[33] = b->green_size; v[34] = b->green_shift; v[35] = b->blue_size; v[36] = b->blue_shift;
    *(volatile u64 *)(v + 40) = b->fb_base;
    *(volatile u32 *)(unsigned long)(MW_RAM_BASE + 0x504u) = b->vol_base;
    *(volatile u32 *)(unsigned long)(MW_RAM_BASE + 0x508u) = b->vol_id;
}
#endif
