/* SPDX-License-Identifier: GPL-3.0-only */
/* handoff.c -- the AArch64 half of MiniWin's UEFI loader (src/boot/uefi/loader.c), for QEMU's `virt` machine (1.1-alpha-15-w).
 *
 * The firmware (EDK II, AAVMF) leaves the CPU at EL1 (or EL2) with the MMU on and the RAM identity-mapped, which is all the kernel needs to start: it keeps that map until it
 * makes its own. RAM on `virt` starts at 0x40000000, so the kernel and every fixed region of the memory map (src/arch/i386/mm/memmap.h) are placed at MW_RAM_BASE + the x86 offsets.
 * What the loader does here: debug output on the PL011 UART (the same one the firmware uses, 0x09000000), copy the kernel to its address once the boot services are gone, make
 * the copy visible to instruction fetch (clean the data cache, invalidate the instruction cache), and branch to it with x0 = the boot information. Interrupts are masked
 * (DAIF) and stay so until the kernel installs its own vectors. */
#include "kernel/bootinfo.h"
#include "kernel/types.h"

const u64 mw_kernel_base      = 0x40900000ull;
const u64 mw_kernel_max_bytes = 0x200000ull;
const u64 mw_ram_start        = 0x40000000ull;
const u64 mw_ram_min_bytes    = 0x1000000ull;       /* 16 MB from the start of RAM: the fixed regions end at +0xB00000, the rest is heap */

void mw_dbg_putc(char c) {
    volatile u32 *uart = (volatile u32 *)0x09000000ull;
    for (int i = 0; i < 100000 && (uart[6] & 0x20u); i++) { }        /* UARTFR.TXFF */
    uart[0] = (u32)(unsigned char)c;
}

void mw_handoff(const mw_bootinfo_t *b) __attribute__((noreturn));
void mw_handoff(const mw_bootinfo_t *b) {
    __asm__ volatile ("msr daifset, #0xf" : : : "memory");
    volatile u8 *d = (volatile u8 *)b->kernel_base; const volatile u8 *s = (const volatile u8 *)b->kernel_src;
    for (u64 i = 0; i < b->kernel_size; i++) d[i] = s[i];
    volatile u8 *bi = (volatile u8 *)(mw_ram_start + MW_BOOTINFO_OFFSET);
    for (u64 i = 0; i < sizeof *b; i++) bi[i] = ((const u8 *)b)[i];
    /* The firmware maps data (where the kernel now is) as no-execute and leaves its page tables, its caches and its exception vectors behind. The kernel gets a clean machine: everything it
     * needs is written back to memory (clean AND invalidate the data cache by address, to the point of coherency, since the next accesses bypass the caches), then the MMU and the caches are
     * switched off -- the identity map made the addresses the same, so the next instruction is the one after this one -- and the kernel makes its own tables (src/arch/aarch64/entry/kentry.S). */
    u64 ctr; __asm__ volatile ("mrs %0, ctr_el0" : "=r"(ctr));
    u64 dline = 4ull << ((ctr >> 16) & 15);
    for (u64 a = b->kernel_base & ~(dline - 1); a < b->kernel_base + b->kernel_size; a += dline) __asm__ volatile ("dc civac, %0" : : "r"(a) : "memory");
    for (u64 a = (u64)bi & ~(dline - 1); a < (u64)bi + sizeof *b; a += dline) __asm__ volatile ("dc civac, %0" : : "r"(a) : "memory");
    __asm__ volatile ("dsb sy" : : : "memory");
    u64 el; __asm__ volatile ("mrs %0, CurrentEL" : "=r"(el));
    register u64 x0 __asm__("x0") = (u64)bi;
    register u64 entry __asm__("x1") = b->kernel_base;
    if ((el >> 2) == 2) {
        __asm__ volatile ("mrs x2, sctlr_el2\n mov x3, #0x1005\n bic x2, x2, x3\n msr sctlr_el2, x2\n isb\n ic iallu\n dsb nsh\n isb\n br x1" : : "r"(x0), "r"(entry) : "x2", "x3", "memory");
    } else {
        __asm__ volatile ("mrs x2, sctlr_el1\n mov x3, #0x1005\n bic x2, x2, x3\n msr sctlr_el1, x2\n isb\n ic iallu\n dsb nsh\n isb\n br x1" : : "r"(x0), "r"(entry) : "x2", "x3", "memory");
    }
    __builtin_unreachable();
}
