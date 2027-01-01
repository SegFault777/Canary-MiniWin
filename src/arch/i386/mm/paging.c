/* SPDX-License-Identifier: GPL-3.0-only */
/* paging.c -- the definitions of arch/i386/mm/paging.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "sdk/include/mwp_abi.h"
#include "arch/i386/mm/paging.h"
#include "arch/i386/irq/fatal.h"
#include "arch/i386/mm/memmap.h"
#include "kernel/types.h"
#include "mm/heap/mm.h"

#if !defined(MW_X86_64) && !defined(MW_AARCH64)
extern u8 _kernel_start[];                /* linker/i386/link.ld: where the kernel (unpacked by the boot loader) starts */

extern u8 _ro_end[];                     /* linker/i386/link.ld: end of the kernel's code + constants, page aligned */

u32 *pg_dir = 0;

u32 *pg_cur_dir = 0;                /* the directory CR3 holds right now (the kernel's, or a ring-3 program's: see as_enter below) */

int  pg_enabled = 0;

static u32 pg_tables = 0;

u32 pg_guards = 0;

u32 pg_ro_pages = 0;

static u32 pg_ram_top = 0;

/* Makes the 4 KB page at `addr` inaccessible (any touch faults). 1 = done; 0 = not possible (paging off, or the address is in a 4 MB page). */
int paging_guard(void *addr) {
    u32 a = (u32)(unsigned long)addr & ~0xFFFu;
    u32 *e = pg_enabled ? pg_pte(a) : 0;
    if (!e) return 0;
    if (*e & PG_P) { *e &= ~PG_P; pg_guards++; pg_invlpg(a); }
    return 1;
}

/* Gives it back (call this BEFORE freeing the memory: mm_page_alloc() clears pages it hands out, which would fault on a guard). */
void paging_unguard(void *addr) {
    u32 a = (u32)(unsigned long)addr & ~0xFFFu;
    u32 *e = pg_enabled ? pg_pte(a) : 0;
    if (e && !(*e & PG_P)) { *e = a | PG_P | PG_RW; if (pg_guards) pg_guards--; pg_invlpg(a); }
}

pg_tss_t pg_tss_main;

static pg_tss_t pg_tss_df;

static u32 pg_gdt5[7 * 2];                                         /* null, code, data (copied from stage 2), main TSS (0x18), double-fault TSS (0x20), user code (0x2B), user data (0x33) */

static u8  pg_df_stack[8192] __attribute__((aligned(16)));

static void pg_gdt_tss(int index, const void *tss) {
    u32 base = (u32)(unsigned long)tss, limit = (u32)sizeof(pg_tss_t) - 1;
    pg_gdt5[index * 2]     = (limit & 0xFFFFu) | ((base & 0xFFFFu) << 16);
    pg_gdt5[index * 2 + 1] = ((base >> 16) & 0xFFu) | (0x89u << 8) | (limit & 0xF0000u) | (base & 0xFF000000u);   /* present, ring 0, 32-bit TSS (available) */
}

static void pg_df_entered(void) __attribute__((noreturn));

static void pg_df_entered(void) {
    u32 fl;                                                         /* we got here by a task switch: the NT flag is set -- clear it */
    __asm__ volatile ("pushfl; popl %0" : "=r"(fl));
    fl &= ~0x4000u;
    __asm__ volatile ("pushl %0; popfl" : : "r"(fl) : "cc");
    pg_gdt_tss(3, &pg_tss_main); pg_gdt_tss(4, &pg_tss_df);          /* both TSS descriptors available again ... */
    __asm__ volatile ("ltr %%ax" : : "a"((u16)PG_SEL_TSS_MAIN));     /* ... and TR back on the main one, so the next double fault can be taken */
    u32 f[13];                                                      /* what the faulting code was doing, in the layout cpu_fault() reads */
    f[0] = pg_tss_main.edi; f[1] = pg_tss_main.esi; f[2] = pg_tss_main.ebp; f[3] = pg_tss_main.esp; f[4] = pg_tss_main.ebx;
    f[5] = pg_tss_main.edx; f[6] = pg_tss_main.ecx; f[7] = pg_tss_main.eax; f[8] = 8; f[9] = 0;
    f[10] = pg_tss_main.eip; f[11] = pg_tss_main.cs; f[12] = pg_tss_main.eflags;
    cpu_fault(f);                                                   /* a program in a window is stopped there; otherwise the error screen */
    for (;;) { }
}

/* ---------------------------------------------------------------- switching paging on */
static void pg_build_gdt(void) {
    struct { u16 limit; u32 base; } __attribute__((packed)) old;
    __asm__ volatile ("sgdt %0" : "=m"(old));
    const u32 *src = (const u32 *)(unsigned long)old.base;
    for (int i = 0; i < 6; i++) pg_gdt5[i] = src[i];                 /* null, code, data: the flat segments stage 2 made */
    pg_tss_main.ss0 = 0x10; pg_tss_main.esp0 = MW_STACK_TOP; pg_tss_main.iomap = (u16)sizeof(pg_tss_t);
    pg_tss_df.eip = (u32)(unsigned long)pg_df_entered; pg_tss_df.eflags = 2;
    pg_tss_df.esp = (u32)(unsigned long)pg_df_stack + sizeof pg_df_stack - 16; pg_tss_df.ss0 = 0x10;
    pg_tss_df.cs = 0x08; pg_tss_df.ss = pg_tss_df.ds = pg_tss_df.es = pg_tss_df.fs = pg_tss_df.gs = 0x10;
    pg_tss_df.cr3 = (u32)(unsigned long)pg_dir; pg_tss_main.cr3 = (u32)(unsigned long)pg_dir; pg_tss_df.iomap = (u16)sizeof(pg_tss_t);
    pg_gdt_tss(3, &pg_tss_main); pg_gdt_tss(4, &pg_tss_df);
    pg_gdt5[10] = 0x0000FFFFu; pg_gdt5[11] = 0x00CFFA00u;             /* 5: user code: base 0, limit 4 GB, present, DPL 3, execute/read, 32-bit */
    pg_gdt5[12] = 0x0000FFFFu; pg_gdt5[13] = 0x00CFF200u;             /* 6: user data: the same, read/write */
    struct { u16 limit; u32 base; } __attribute__((packed)) d = { (u16)(sizeof pg_gdt5 - 1), (u32)(unsigned long)pg_gdt5 };
    __asm__ volatile ("lgdt %0" : : "m"(d));                         /* same flat code/data, two TSS descriptors more: no segment register needs reloading */
    __asm__ volatile ("ltr %%ax" : : "a"((u16)PG_SEL_TSS_MAIN));
    idt_gates[8].lo = (u32)PG_SEL_TSS_DF << 16;                      /* vector 8 = a task gate to the DF TSS: its own stack */
    idt_gates[8].hi = 0x8500u;                                       /* present, ring 0, type 5 (task gate) */
}

/* Builds the tables and switches paging on. Returns 1 if it is on, 0 if it was left off (no PSE, not enough memory): the kernel then runs
 * exactly as before. Call after mm_init_boot() and idt_init(). */
int paging_init(void) {
    u32 a, b, c, d;
    __asm__ volatile ("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1));
    if (!(d & 8u)) return 0;                                         /* no 4 MB pages: not worth building the map two ways */
    u32 kb = *(volatile u32 *)(unsigned long)MW_BIOS_RAMKB;
    u32 ram_top = kb >= 0x400000u ? 0xFFFFF000u : kb * 1024u;
    pg_ram_top = ram_top;
    u32 ram4k = ram_top < PG_4K_LIMIT ? ram_top : PG_4K_LIMIT;
    u32 chunks = (ram4k + 0x3FFFFFu) >> 22;                          /* 4 MB chunks with a table of their own (the last one is mapped whole) */
    u32 *dir = (u32 *)mm_page_alloc();
    if (!dir) return 0;
    u32 *tabs[256];
    if (chunks > 256) chunks = 256;
    for (u32 i = 0; i < chunks; i++) {
        tabs[i] = (u32 *)mm_page_alloc();
        if (!tabs[i]) { for (u32 k = 0; k < i; k++) mm_pages_free(tabs[k], 1); mm_pages_free(dir, 1); return 0; }
    }
    u32 ro_end = (u32)(unsigned long)_ro_end, guard_stack = MW_STACK_TOP - MW_STACK_BYTES;
    for (u32 i = 0; i < chunks; i++) {
        for (u32 j = 0; j < 1024; j++) {
            u32 addr = (i * 1024u + j) * 4096u, fl = PG_P | PG_RW;
            if (addr == 0) { tabs[i][j] = 0; continue; }             /* the null page */
            if (addr == guard_stack) { tabs[i][j] = 0; pg_guards++; continue; }      /* under the kernel stack */
            if (addr >= (u32)(unsigned long)_kernel_start && addr < ro_end) { fl = PG_P; pg_ro_pages++; }      /* kernel code + constants: read-only */
            tabs[i][j] = addr | fl;
        }
        dir[i] = (u32)(unsigned long)tabs[i] | PG_P | PG_RW | PG_US;      /* user/supervisor is decided per page: every PTE below has US = 0 unless ring3.h hands it to a program */
    }
    for (u32 i = chunks; i < 1024; i++) dir[i] = (i << 22) | PG_P | PG_RW | PG_PS;   /* the rest of the 4 GB: 4 MB pages */
    pg_dir = dir; pg_cur_dir = dir; pg_tables = chunks;
    pg_build_gdt();
    __asm__ volatile (
        "movl %%cr4, %%eax\n orl $0x10, %%eax\n movl %%eax, %%cr4\n"           /* PSE */
        "movl %0, %%cr3\n"
        "movl %%cr0, %%eax\n orl $0x80010000, %%eax\n movl %%eax, %%cr0\n"      /* PG | WP */
        "jmp 1f\n1:\n" : : "r"((u32)(unsigned long)dir) : "eax", "memory");
    pg_enabled = 1;
    return 1;
}

int as_create(as_t *as, u32 owner) {
    as->npriv = 0; as->dir = 0; as->owner = owner;
    if (!pg_enabled) return 0;
    u32 *d = (u32 *)mm_pages_alloc_zo(1, 1, owner);
    if (!d) return 0;
    for (u32 i = 0; i < 1024; i++) d[i] = pg_dir[i];
    as->dir = d;
    return 1;
}

/* The program's private table for the 4 MB region of `addr` (made on first use). 0 = not possible (a 4 MB page, no memory, too many regions). */
static u32 *as_pt(as_t *as, u32 addr) {
    if (!as->dir) return 0;
    u32 idx = addr >> 22, pde = as->dir[idx];
    /* the large-program window (MWP4_BASE) is outside the RAM's own tables: it gets an empty table of the program's, if no RAM is there */
    int window = addr >= MWP4_BASE && addr < MWP4_BASE + MWP4_SPACE && idx >= pg_tables;
    if (!(pde & PG_P) || ((pde & PG_PS) && !window)) return 0;
    for (int k = 0; k < as->npriv; k++) if (as->priv[k].idx == idx) return as->priv[k].pt;
    if (as->npriv >= PG_AS_PT_MAX) return 0;
    u32 *pt = (u32 *)mm_pages_alloc_zo(1, 1, as->owner);
    if (!pt) return 0;
    if (!(pde & PG_PS)) {
        const u32 *src = (const u32 *)(pde & ~0xFFFu);
        for (u32 i = 0; i < 1024; i++) pt[i] = src[i];
    }
    as->dir[idx] = (u32)(unsigned long)pt | PG_P | PG_RW | PG_US;
    as->priv[as->npriv].idx = idx; as->priv[as->npriv].pt = pt; as->npriv++;
    return pt;
}

/* Maps the physical page `phys` at virtual `virt` in the program's space with `flags` (PG_P | PG_RW | PG_US ...). */
int as_map_page(as_t *as, u32 virt, u32 phys, u32 flags) {
    u32 *pt = as_pt(as, virt);
    if (!pt) return 0;
    pt[(virt >> 12) & 1023u] = (phys & ~0xFFFu) | flags;
    return 1;
}

/* Gives (on = 1) or takes back (on = 0) the user bit of the identity-mapped pages of [addr, addr + bytes) in the program's space (the kernel's own table is not touched). */
int as_user_range(as_t *as, u32 addr, u32 bytes, int on) {
    for (u32 a = addr & ~0xFFFu; a < addr + bytes; a += 4096u) {
        u32 *pt = as_pt(as, a);
        if (!pt) return 0;
        u32 *e = &pt[(a >> 12) & 1023u];
        if (!(*e & PG_P)) continue;
        if (on) *e |= PG_US; else *e &= ~PG_US;
    }
    return 1;
}

void as_unmap(as_t *as, u32 addr) {                       /* the page at addr is not there for this program at all (a guard page) */
    u32 *pt = as_pt(as, addr);
    if (pt) pt[(addr >> 12) & 1023u] &= ~PG_P;
}

void as_destroy(as_t *as) {
    for (int k = 0; k < as->npriv; k++) mm_pages_free_o(as->priv[k].pt, 1, as->owner);
    as->npriv = 0;
    if (as->dir) mm_pages_free_o(as->dir, 1, as->owner);
    as->dir = 0;
}

/* Is every byte of [addr, addr + len) in present user pages of the live address space (writable ones if `write`)? len 0 is always fine. Ring 0 could
 * read anything, so this is the check that stops a program from handing the kernel a pointer into the kernel. */
int pg_user_ok(u32 addr, u32 len, int write) {
    if (!len) return 1;
    if (!pg_enabled || addr + len < addr) return 0;
    u32 *dir = pg_cur_dir ? pg_cur_dir : pg_dir;
    for (u32 a = addr & ~0xFFFu; a < addr + len; a += 4096u) {
        u32 *e = pg_pte_in(dir, a);
        if (!e || (*e & (PG_P | PG_US)) != (PG_P | PG_US) || (write && !(*e & PG_RW))) return 0;
        if (a + 4096u < a) break;
    }
    return 1;
}
#endif /* !MW_X86_64: the 64-bit kernel uses arch/x86_64/mm/paging.c */
