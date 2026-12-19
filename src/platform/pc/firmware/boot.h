/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_SYS_BOOT_H
#define MW_SYS_BOOT_H
#include "kernel/types.h"
#include "arch/i386/mm/memmap.h"

/* sys/boot.h -- everything kmain used to do once before its loop: serial, video mode, syscall table, PCI, network, saved files, window slots.
 * (Split out of kmain() in pre-29; still one translation unit -- see the module map in kernel.c.) */

/* Reads a u32 the boot loader left at a fixed low-memory address. The empty asm hides the constant address from the
 * optimizer, which otherwise warns that "address 0x504" is outside any object (it is: it is a hardware/loader
 * contract, not a C object). */
static inline u32 boot_info_u32(u32 addr) {
    volatile u32 *p = (volatile u32 *)(unsigned long)(addr + MW_RAM_BASE);   /* (the same offsets from where RAM starts on every platform) */
    __asm__ volatile ("" : "+r"(p));
    return *p;
}

void kernel_boot(void);

#endif
