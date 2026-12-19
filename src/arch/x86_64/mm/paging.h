/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_X86_64_PAGING_H
#define MW_X86_64_PAGING_H
#include "kernel/types.h"

/* arch/x86_64/mm/paging.h -- the x86-64 side of arch/i386/mm/paging.h (1.1-alpha-15-w): the same promises (an identity map, no page 0, a read-only kernel image, guard pages,
 * an address space per ring-3 program) over four-level tables. It is included by arch/i386/mm/paging.h when MW_X86_64 is defined; read that file's comment first.
 *
 * THE MAP. PML4[0] -> a PDPT whose four entries are four page directories (one per GB, 512 entries of 2 MB each): the first 4 GB, virtual = physical, exactly the range the
 * kernel has always lived in (the 64-bit kernel keeps every address below 4 GB -- the code, the stacks, the heap, the frame buffer, the device registers -- which is why the
 * u32 addresses of the drivers still work). RAM below 1 GB gets 4 KB pages (one table per 2 MB) so single pages can be guarded or made read-only; everything else is 2 MB pages.
 * Nothing is mapped above 4 GB.
 *
 * A PROGRAM'S ADDRESS SPACE is its own PML4 and PDPT; the PDPT starts out pointing at the kernel's four directories, and a directory (and below it a table) is copied the first
 * time the program gets a page in that 1 GB (that 2 MB). Programs are 32-bit and run in COMPATIBILITY MODE (GDT 0x2B/0x33, 4 GB flat, DPL 3); they ask the kernel for things
 * through `int 0x80` exactly as on i386 (ring3.c), so the SDK, the .MWP format and the compat runtime did not change. */
#define PG_P   1ull
#define PG_RW  2ull
#define PG_US  4ull
#define PG_PS  0x80ull
#define PG_4K_LIMIT 0x40000000u          /* RAM below 1 GB gets 4 KB pages */
typedef u64 pg_ent_t;

extern pg_ent_t *pg_dir;                 /* the kernel's PML4 */
extern pg_ent_t *pg_cur_dir;             /* the PML4 CR3 holds right now */
extern int  pg_enabled;
extern u32 pg_guards;
extern u32 pg_ro_pages;

static inline void pg_invlpg(u32 a) { __asm__ volatile ("invlpg (%0)" : : "r"((unsigned long)a) : "memory"); }
pg_ent_t *pg_pte(u32 a);                 /* the kernel's 4 KB entry for a, 0 if there is none (a 2 MB page, paging off) */
int paging_guard(void *addr);
void paging_unguard(void *addr);

/* the 64-bit TSS: where the CPU finds the kernel stack for a ring-3 -> ring-0 switch (rsp0) and the double-fault stack (ist1) */
typedef struct { u32 res0; u64 rsp0, rsp1, rsp2, res1, ist[7], res2; u16 res3, iomap; } __attribute__((packed)) pg_tss_t;
extern pg_tss_t pg_tss_main;
#define PG_SEL_UCODE 0x2Bu               /* ring 3, 32-bit (compatibility mode) code, 4 GB flat */
#define PG_SEL_UDATA 0x33u
#define PG_SEL_TSS_MAIN 0x18u
#define PG_SEL_KCODE 0x08u
#define PG_SEL_KDATA 0x10u
static inline void pg_set_kstack(u32 top) { pg_tss_main.rsp0 = top; }       /* the stack int 0x80, the timer and every fault of a ring-3 program land on */
int paging_init(void);
/* A device register block ABOVE 4 GB (a 64-bit PCI BAR the firmware put there: QEMU's xHCI under OVMF) cannot be reached by the u32 addresses the drivers use. This maps `bytes` of it, uncached,
 * into the MMIO WINDOW -- virtual 0x40000000..0x7FFFFFFF, 2 MB per mapping, which is RAM the kernel never uses (the heap stops at 1 GB) -- and returns the u32 virtual address (0 = no room).
 * The window is part of the kernel's own directory, which every program's directory shares. */
#define PG_MMIO_WINDOW 0x40000000u
u32 pg_map_mmio(u64 phys, u32 bytes);

#define PG_AS_PT_MAX 48                  /* private tables per program (each covers 2 MB: twice as many as on i386, whose tables covered 4 MB) */
typedef struct {
    pg_ent_t *dir;                       /* the program's PML4 */
    pg_ent_t *pdpt;
    pg_ent_t *pd[4];                     /* private copies of the kernel's directories (0 = still the kernel's own) */
    struct { u32 idx; pg_ent_t *pt; } priv[PG_AS_PT_MAX];
    int npriv;
    u32 owner;
} as_t;

pg_ent_t *pg_pte_in(pg_ent_t *dir, u32 a);
int as_create(as_t *as, u32 owner);
int as_map_page(as_t *as, u32 virt, u32 phys, u32 flags);
int as_user_range(as_t *as, u32 addr, u32 bytes, int on);
void as_unmap(as_t *as, u32 addr);
void as_destroy(as_t *as);
static inline void as_enter(as_t *as) {
    if (!as->dir) return;
    pg_cur_dir = as->dir;
    __asm__ volatile ("mov %0, %%cr3" : : "r"((unsigned long)as->dir) : "memory");
}
static inline void as_leave(void) {
    if (!pg_enabled) return;
    pg_cur_dir = pg_dir;
    __asm__ volatile ("mov %0, %%cr3" : : "r"((unsigned long)pg_dir) : "memory");
}
int pg_user_ok(u32 addr, u32 len, int write);
#endif
