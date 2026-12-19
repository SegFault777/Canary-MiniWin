/* SPDX-License-Identifier: GPL-3.0-only */
/* handoff.c -- the x86-64 half of MiniWin's UEFI loader (src/boot/uefi/loader.c): the debug serial port, the numbers the kernel is built for, and the jump.
 *
 * The firmware leaves the CPU in 64-bit long mode with ITS page tables and ITS descriptor tables. The kernel is linked to run at MW_KERNEL_BASE with an identity map,
 * so the loader gives it one before it jumps: the first 4 GB mapped with 2 MB pages (six pages at LOADER_TABLES -- below the kernel, in memory the kernel keeps clear
 * until its own paging is up). The kernel's entry code (src/arch/x86_64/entry/kentry.asm) loads its own GDT first thing and builds its own page tables later, in
 * paging_init(), so nothing of the loader's stays in use.
 *
 * The 32-bit BIOS loader leaves a handful of numbers in low memory and the drivers read them there; this loader leaves the same ones, so the drivers did not change: the
 * RAM size in KB at 0x9200, a VBE mode info block at 0x9000 (only the fields vga.c reads), the installation's base sector at 0x504 and id at 0x508. A full copy of the
 * boot information (include/kernel/bootinfo.h) is at MW_BOOTINFO_ADDR. */
#include "kernel/bootinfo.h"
#include "kernel/types.h"

#define LOADER_TABLES 0x20000u

const u64 mw_kernel_base      = 0x900000ull;
const u64 mw_kernel_max_bytes = 0x200000ull;        /* the file (code + data); the .bss behind it is the kernel's own business: MW_KERNEL_END is 0xB00000 on x86-64 */
const u64 mw_ram_start        = 0x100000ull;
const u64 mw_ram_min_bytes    = 0xB00000ull;        /* 1 MB .. 12 MB: the stack, the buffers, the kernel region (to MW_KERNEL_END), and a little heap */

static inline void outb(u16 port, u8 v) { __asm__ volatile ("outb %0, %1" : : "a"(v), "Nd"(port)); }
static inline u8 inb(u16 port) { u8 v; __asm__ volatile ("inb %1, %0" : "=a"(v) : "Nd"(port)); return v; }

void mw_dbg_putc(char c) {                           /* COM1; QEMU's -serial file: makes it readable by the tests */
    for (int i = 0; i < 100000 && !(inb(0x3FD) & 0x20); i++) { }
    outb(0x3F8, (u8)c);
}

static void zero(void *p, u64 n) { volatile u8 *b = p; while (n--) *b++ = 0; }

static u8 loader_stack[16384] __attribute__((aligned(16)));              /* the firmware's stack may lie in memory the kernel is about to be copied over: from here on this one is used */
static void handoff_on_own_stack(const mw_bootinfo_t *b) __attribute__((noreturn, used));
void mw_handoff(const mw_bootinfo_t *b) __attribute__((noreturn));
void mw_handoff(const mw_bootinfo_t *b) {
    __asm__ volatile ("cli\n mov %0, %%rsp\n mov %1, %%rdi\n call *%2" : : "r"(loader_stack + sizeof loader_stack - 32), "r"(b), "r"(handoff_on_own_stack) : "memory");
    __builtin_unreachable();
}
static void handoff_on_own_stack(const mw_bootinfo_t *b) {
    __asm__ volatile ("cli");
    volatile u64 *pml4 = (volatile u64 *)(u64)LOADER_TABLES, *pdpt = (volatile u64 *)(u64)(LOADER_TABLES + 0x1000), *pd = (volatile u64 *)(u64)(LOADER_TABLES + 0x2000);
    zero((void *)(u64)LOADER_TABLES, 6 * 4096);
    pml4[0] = (LOADER_TABLES + 0x1000) | 3;
    for (u32 g = 0; g < 4; g++) pdpt[g] = (LOADER_TABLES + 0x2000 + g * 0x1000) | 3;
    for (u32 i = 0; i < 2048; i++) pd[i] = ((u64)i << 21) | 0x83;                   /* present, writable, 2 MB page */
    __asm__ volatile ("mov %0, %%cr3" : : "r"((u64)LOADER_TABLES) : "memory");     /* the whole first 4 GB, identity: from here low memory (page 0 included) can be written */

    {   /* the kernel to its address (page tables first: that range may not be reachable by the firmware's own map) */
        u64 n = b->kernel_size, d = b->kernel_base, sr = b->kernel_src;
        __asm__ volatile ("cld\n rep movsb" : "+D"(d), "+S"(sr), "+c"(n) : : "memory");
    }
    /* the BIOS contract */
    u64 top = b->ram_top > 0xFFFFF000ull ? 0xFFFFF000ull : b->ram_top;
    *(volatile u32 *)0x9200 = (u32)(top >> 10);
    zero((void *)0x9000, 0x100);
    *(volatile u16 *)(0x9000 + 16) = (u16)b->fb_pitch;
    *(volatile u16 *)(0x9000 + 18) = (u16)b->fb_w;
    *(volatile u16 *)(0x9000 + 20) = (u16)b->fb_h;
    *(volatile u8  *)(0x9000 + 25) = (u8)b->fb_bpp;
    *(volatile u8  *)(0x9000 + 27) = 6;                                              /* direct colour */
    *(volatile u8  *)(0x9000 + 31) = b->red_size;   *(volatile u8 *)(0x9000 + 32) = b->red_shift;
    *(volatile u8  *)(0x9000 + 33) = b->green_size; *(volatile u8 *)(0x9000 + 34) = b->green_shift;
    *(volatile u8  *)(0x9000 + 35) = b->blue_size;  *(volatile u8 *)(0x9000 + 36) = b->blue_shift;
    *(volatile u64 *)(0x9000 + 40) = b->fb_base;                                     /* (8 bytes: the 64-bit kernel reads PhysBasePtr as a pointer) */
    *(volatile u32 *)0x504 = b->vol_base;
    *(volatile u32 *)0x508 = b->vol_id;
    for (u32 i = 0; i < sizeof *b; i++) ((volatile u8 *)(u64)MW_BOOTINFO_ADDR)[i] = ((const u8 *)b)[i];

    u64 entry = b->kernel_base;
    __asm__ volatile ("mov %0, %%edi\n jmp *%1" : : "i"(MW_BOOTINFO_ADDR), "r"(entry) : "rdi");
    __builtin_unreachable();
}
