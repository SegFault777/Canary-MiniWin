/* SPDX-License-Identifier: GPL-3.0-only */
/* mmu.c (AArch64) -- the kernel's own page tables and the memory-management unit switched on (1.1-alpha-15-w).
 *
 * The map is the simplest one that gives every access the right memory type: virtual = physical for the first 4 GB, in four 1 GB blocks.
 *   0x00000000 - 0x3FFFFFFF  device memory (nGnRnE): the interrupt controller, the UART, the clock, PCI's configuration space (ECAM) and its 32-bit address window (QEMU's virt
 *                            machine with highmem=off keeps all of them below RAM)
 *   0x40000000 - 0xBFFFFFFF  normal memory, write-back cached, inner shareable: RAM (the frame buffer the firmware makes for ramfb lives in it too)
 *   0xC0000000 - 0xFFFFFFFF  device memory
 * It is made before anything else runs (kentry.S) because normal memory is what lets the exclusive load/store instructions behind Rust's atomics work, and caches make the kernel
 * orders of magnitude faster than the uncached "device" accesses it starts with. There are no guard pages or read-only kernel pages here yet: that is what the x86 kernels' paging.c
 * adds on top of the same identity map. The kernel stays below 4 GB (as everywhere: its addresses are 32 bits wide).
 * Compiled with -mgeneral-regs-only -mstrict-align: it runs with the MMU off, where unaligned accesses fault. */
#ifdef MW_AARCH64
#include "kernel/types.h"

static u64 a64_l1[512] __attribute__((aligned(4096)));

void a64_mmu_init(void) {
    const u64 af = 1ull << 10, blk = 1ull;
    const u64 dev = blk | (0ull << 2) | (2ull << 8) | af | (1ull << 53) | (1ull << 54);      /* AttrIndx 0 (device), outer shareable, accessed, never executable */
    const u64 nrm = blk | (1ull << 2) | (3ull << 8) | af;                                    /* AttrIndx 1 (normal write-back), inner shareable */
    a64_l1[0] = 0x00000000ull | dev;
    a64_l1[1] = 0x40000000ull | nrm;
    a64_l1[2] = 0x80000000ull | nrm;
    a64_l1[3] = 0xC0000000ull | dev;
    u64 mmfr0; __asm__ volatile ("mrs %0, id_aa64mmfr0_el1" : "=r"(mmfr0));
    u64 tcr = 32ull | (1ull << 8) | (1ull << 10) | (3ull << 12) | (0ull << 14) | (1ull << 23) | ((mmfr0 & 7ull) << 32);   /* 32-bit addresses, 4 KB pages, walks cached, TTBR1 off, size from the CPU */
    __asm__ volatile (
        "msr mair_el1, %0\n msr tcr_el1, %1\n msr ttbr0_el1, %2\n isb\n"
        "tlbi vmalle1\n dsb nsh\n isb\n ic iallu\n dsb nsh\n isb\n"
        "mrs x9, sctlr_el1\n orr x9, x9, %3\n msr sctlr_el1, x9\n isb\n"
        : : "r"(0xFF00ull), "r"(tcr), "r"((u64)(unsigned long)a64_l1), "r"((1ull << 0) | (1ull << 2) | (1ull << 12)) : "x9", "memory");
}
#endif
