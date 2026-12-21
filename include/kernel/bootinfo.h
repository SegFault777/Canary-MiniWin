/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_KERNEL_BOOTINFO_H
#define MW_KERNEL_BOOTINFO_H
#include "kernel/types.h"

/* include/kernel/bootinfo.h -- what the UEFI boot loader (src/boot/uefi/loader.c) tells the 64-bit kernels, in one place.
 *
 * The 32-bit kernel booted by the BIOS (src/arch/i386/boot/stage2.asm) gets the same facts as numbers at fixed low addresses (the RAM size in KB at 0x9200, a VBE mode
 * info block at 0x9000, the installation's base sector and id at 0x504/0x508). The x86-64 kernel is booted by the same sort of loader contract so that the drivers did not
 * have to change: the loader fills THOSE addresses too (src/arch/x86_64/boot/handoff.c). This structure is the complete, architecture-neutral version of it -- it is
 * what the AArch64 kernel is given (its RAM does not start at 0, so it has no "low memory" to leave notes in) and a copy of it sits at MW_BOOTINFO_ADDR on x86-64. */
#define MW_BOOTINFO_MAGIC  0x544F4F4257494D4Dull        /* "MMIWBOOT" in memory */
#define MW_BOOTINFO_OFFSET 0x9300u                      /* ... and this far above the start of RAM on AArch64 (RAM starts at 0x40000000 on QEMU's virt) */
#define MW_BOOTINFO_ADDR   0x9300u                      /* x86-64: where the loader leaves its copy (below the kernel, above the 0x9000 VBE block and the 0x9200 RAM size) */

typedef struct {
    u64 magic;                      /* MW_BOOTINFO_MAGIC */
    u32 version;                    /* 1 */
    u32 size;                       /* sizeof(mw_bootinfo_t) */
    u64 ram_base;                   /* the first byte of the RAM the kernel owns (0 on x86-64; the start of the usable RAM on AArch64) */
    u64 ram_top;                    /* one past the last byte of the contiguous usable RAM that starts at the kernel's own region */
    u64 kernel_base, kernel_size;   /* where the kernel image (the file, before .bss) is when the kernel starts, and its size */
    u64 kernel_src;                 /* loader -> arch only: where the loader read the file to; the arch's handoff copies it to kernel_base once the firmware has let go of that memory */
    u64 fb_base;                    /* the frame buffer (GOP), 0 = none */
    u32 fb_w, fb_h, fb_pitch;       /* pixels, pixels, BYTES per line */
    u32 fb_bpp;
    u8  red_size, red_shift, green_size, green_shift, blue_size, blue_shift, pad0[2];
    u32 vol_base, vol_id;           /* the MiniWin volume: its first sector on the boot disk and its install id (what the BIOS boot sector carries at 424..439) */
    u64 acpi_rsdp;                  /* the ACPI RSDP from the UEFI configuration table, 0 = none */
    u64 dtb;                        /* AArch64: the flattened device tree, 0 = none */
    u32 arch;                       /* 1 = x86-64 UEFI, 2 = AArch64 UEFI */
    u32 flags;                      /* loader -> kernel: bit 0 = the free RAM was filled with 0xA5 (BOOT.CFG poison=1) */
} mw_bootinfo_t;

#endif
