/* SPDX-License-Identifier: GPL-3.0-only */
/* paging.c (x86-64) -- the definitions of arch/x86_64/mm/paging.h. Same behaviour as arch/i386/mm/paging.c, four-level tables; see the header for the map. */
#ifdef MW_X86_64
#include "arch/i386/mm/paging.h"
#include "arch/i386/irq/fatal.h"
#include "arch/i386/mm/memmap.h"
#include "kernel/types.h"
#include "mm/heap/mm.h"

extern u8 _kernel_start[];
extern u8 _ro_end[];
extern u64 gdt64[8];                                               /* kentry.asm: null, kernel code, kernel data, TSS (two slots), user code, user data */

pg_ent_t *pg_dir = 0;
pg_ent_t *pg_cur_dir = 0;
int  pg_enabled = 0;
u32 pg_guards = 0;
u32 pg_ro_pages = 0;
static pg_ent_t *pg_pdpt = 0, *pg_pds[4];
pg_tss_t pg_tss_main;
static u8 pg_df_stack[8192] __attribute__((aligned(16)));

pg_ent_t *pg_pte(u32 a) {
    if (!pg_dir) return 0;
    pg_ent_t pde = pg_pds[a >> 30][(a >> 21) & 511u];
    if (!(pde & PG_P) || (pde & PG_PS)) return 0;                  /* a 2 MB page has no table to edit */
    return (pg_ent_t *)(unsigned long)(pde & ~0xFFFull) + ((a >> 12) & 511u);
}
pg_ent_t *pg_pte_in(pg_ent_t *dir, u32 a) {
    if (!dir) return 0;
    pg_ent_t *pdpt = (pg_ent_t *)(unsigned long)(dir[0] & ~0xFFFull);
    pg_ent_t pdpte = pdpt[a >> 30];
    if (!(pdpte & PG_P)) return 0;
    pg_ent_t pde = ((pg_ent_t *)(unsigned long)(pdpte & ~0xFFFull))[(a >> 21) & 511u];
    if (!(pde & PG_P) || (pde & PG_PS)) return 0;
    return (pg_ent_t *)(unsigned long)(pde & ~0xFFFull) + ((a >> 12) & 511u);
}

int paging_guard(void *addr) {
    u32 a = (u32)(unsigned long)addr & ~0xFFFu;
    pg_ent_t *e = pg_enabled ? pg_pte(a) : 0;
    if (!e) return 0;
    if (*e & PG_P) { *e &= ~PG_P; pg_guards++; pg_invlpg(a); }
    return 1;
}
void paging_unguard(void *addr) {
    u32 a = (u32)(unsigned long)addr & ~0xFFFu;
    pg_ent_t *e = pg_enabled ? pg_pte(a) : 0;
    if (e && !(*e & PG_P)) { *e = (pg_ent_t)a | PG_P | PG_RW; if (pg_guards) pg_guards--; pg_invlpg(a); }
}

/* The GDT is made in kentry.asm (the CPU needs it before any C runs); here the TSS descriptor goes into it and the task register is loaded. Vector 8 (double fault) gets its own stack
 * (IST1): a stack overflow needs a stack to report itself on, which is exactly what has run out. */
static void pg_load_tss(void) {
    u64 base = (u64)(unsigned long)&pg_tss_main, limit = sizeof(pg_tss_t) - 1;
    pg_tss_main.rsp0 = MW_STACK_TOP;
    pg_tss_main.ist[0] = (u64)(unsigned long)pg_df_stack + sizeof pg_df_stack - 16;
    pg_tss_main.iomap = (u16)sizeof(pg_tss_t);
    gdt64[3] = (limit & 0xFFFFull) | ((base & 0xFFFFFFull) << 16) | (0x89ull << 40) | (((limit >> 16) & 0xFull) << 48) | (((base >> 24) & 0xFFull) << 56);
    gdt64[4] = base >> 32;
    __asm__ volatile ("ltr %%ax" : : "a"((u16)PG_SEL_TSS_MAIN));
}

int paging_init(void) {
    u32 kb = *(volatile u32 *)(unsigned long)MW_BIOS_RAMKB;
    u32 ram_top = kb >= 0x400000u ? 0xFFFFF000u : kb * 1024u;
    u32 ram4k = ram_top < PG_4K_LIMIT ? ram_top : PG_4K_LIMIT;
    u32 chunks = (ram4k + 0x1FFFFFu) >> 21;                        /* 2 MB chunks with a table of their own (the last one is mapped whole) */
    if (chunks > 512) chunks = 512;
    pg_ent_t *pml4 = (pg_ent_t *)mm_page_alloc(), *pdpt = (pg_ent_t *)mm_page_alloc();
    pg_ent_t *pds[4];
    for (int g = 0; g < 4; g++) pds[g] = (pg_ent_t *)mm_page_alloc();
    if (!pml4 || !pdpt || !pds[0] || !pds[1] || !pds[2] || !pds[3]) return 0;
    u32 guard_stack = MW_STACK_TOP - MW_STACK_BYTES, kstart = (u32)(unsigned long)_kernel_start, ro_end = (u32)(unsigned long)_ro_end;
    for (u32 i = 0; i < chunks; i++) {
        pg_ent_t *t = (pg_ent_t *)mm_page_alloc();
        if (!t) return 0;                                          /* (the pages taken so far stay taken: this only fails on a machine too small to run anyway) */
        for (u32 j = 0; j < 512; j++) {
            u32 addr = (i * 512u + j) * 4096u; pg_ent_t fl = PG_P | PG_RW;
            if (addr == 0) { t[j] = 0; continue; }                 /* the null page */
            if (addr == guard_stack) { t[j] = 0; pg_guards++; continue; }
            if (addr >= kstart && addr < ro_end) { fl = PG_P; pg_ro_pages++; }
            t[j] = (pg_ent_t)addr | fl;
        }
        pds[0][i] = (pg_ent_t)(unsigned long)t | PG_P | PG_RW | PG_US;           /* user/supervisor is decided per page: every PTE above has US = 0 unless ring3.c hands it to a program */
    }
    for (u32 i = chunks; i < 512; i++) pds[0][i] = ((pg_ent_t)i << 21) | PG_P | PG_RW | PG_PS;
    for (u32 g = 1; g < 4; g++) for (u32 i = 0; i < 512; i++) pds[g][i] = ((pg_ent_t)g << 30) | ((pg_ent_t)i << 21) | PG_P | PG_RW | PG_PS;
    for (int g = 0; g < 4; g++) { pdpt[g] = (pg_ent_t)(unsigned long)pds[g] | PG_P | PG_RW | PG_US; pg_pds[g] = pds[g]; }
    pml4[0] = (pg_ent_t)(unsigned long)pdpt | PG_P | PG_RW | PG_US;
    pg_dir = pml4; pg_cur_dir = pml4; pg_pdpt = pdpt;
    pg_load_tss();
    __asm__ volatile ("mov %0, %%cr3" : : "r"((unsigned long)pml4) : "memory");
    __asm__ volatile ("mov %%cr0, %%rax\n or $0x10000, %%eax\n mov %%rax, %%cr0" : : : "rax", "memory");     /* WP: the kernel obeys read-only pages too */
    pg_enabled = 1;
    return 1;
}

static u32 pg_mmio_slots = 0;
u32 pg_map_mmio(u64 phys, u32 bytes) {
    if (!pg_enabled || pg_mmio_slots >= 256 || bytes == 0) return 0;
    u32 pages = (u32)(((phys & 0xFFFull) + bytes + 4095u) >> 12);
    if (pages > 512) return 0;
    pg_ent_t *pt = (pg_ent_t *)mm_page_alloc();
    if (!pt) return 0;
    for (u32 i = 0; i < 512; i++) pt[i] = i < pages ? ((phys & ~0xFFFull) + (u64)i * 4096u) | PG_P | PG_RW | 0x18ull : 0;      /* 0x18 = PCD | PWT: uncached, as registers must be */
    u32 slot = pg_mmio_slots++;
    pg_pds[1][slot] = (pg_ent_t)(unsigned long)pt | PG_P | PG_RW;
    return PG_MMIO_WINDOW + slot * 0x200000u + (u32)(phys & 0xFFFull);
}

/* ---------------------------------------------------------------- an address space per program */
static pg_ent_t *as_page(u32 owner) { return (pg_ent_t *)mm_pages_alloc_zo(1, 1, owner); }

int as_create(as_t *as, u32 owner) {
    as->npriv = 0; as->dir = 0; as->pdpt = 0; as->owner = owner;
    for (int g = 0; g < 4; g++) as->pd[g] = 0;
    if (!pg_enabled) return 0;
    pg_ent_t *d = as_page(owner), *p = as_page(owner);
    if (!d || !p) { if (d) mm_pages_free_o(d, 1, owner); if (p) mm_pages_free_o(p, 1, owner); return 0; }
    for (int g = 0; g < 4; g++) p[g] = pg_pdpt[g];
    d[0] = (pg_ent_t)(unsigned long)p | PG_P | PG_RW | PG_US;
    as->dir = d; as->pdpt = p;
    return 1;
}

static pg_ent_t *as_pt(as_t *as, u32 addr) {                       /* the program's private table for the 2 MB region of addr (made on first use); 0 = not possible */
    if (!as->dir) return 0;
    u32 g = addr >> 30, idx = addr >> 21;
    if (!as->pd[g]) {
        pg_ent_t *pd = as_page(as->owner);
        if (!pd) return 0;
        const pg_ent_t *src = (const pg_ent_t *)(unsigned long)(as->pdpt[g] & ~0xFFFull);
        for (u32 i = 0; i < 512; i++) pd[i] = src[i];
        as->pd[g] = pd; as->pdpt[g] = (pg_ent_t)(unsigned long)pd | PG_P | PG_RW | PG_US;
    }
    pg_ent_t pde = as->pd[g][idx & 511u];
    if (!(pde & PG_P) || (pde & PG_PS)) return 0;
    for (int k = 0; k < as->npriv; k++) if (as->priv[k].idx == idx) return as->priv[k].pt;
    if (as->npriv >= PG_AS_PT_MAX) return 0;
    pg_ent_t *pt = as_page(as->owner);
    if (!pt) return 0;
    const pg_ent_t *src = (const pg_ent_t *)(unsigned long)(pde & ~0xFFFull);
    for (u32 i = 0; i < 512; i++) pt[i] = src[i];
    as->pd[g][idx & 511u] = (pg_ent_t)(unsigned long)pt | PG_P | PG_RW | PG_US;
    as->priv[as->npriv].idx = idx; as->priv[as->npriv].pt = pt; as->npriv++;
    return pt;
}

int as_map_page(as_t *as, u32 virt, u32 phys, u32 flags) {
    pg_ent_t *pt = as_pt(as, virt);
    if (!pt) return 0;
    pt[(virt >> 12) & 511u] = ((pg_ent_t)phys & ~0xFFFull) | flags;
    return 1;
}
int as_user_range(as_t *as, u32 addr, u32 bytes, int on) {
    for (u32 a = addr & ~0xFFFu; a < addr + bytes; a += 4096u) {
        pg_ent_t *pt = as_pt(as, a);
        if (!pt) return 0;
        pg_ent_t *e = &pt[(a >> 12) & 511u];
        if (!(*e & PG_P)) continue;
        if (on) *e |= PG_US; else *e &= ~PG_US;
    }
    return 1;
}
void as_unmap(as_t *as, u32 addr) {
    pg_ent_t *pt = as_pt(as, addr);
    if (pt) pt[(addr >> 12) & 511u] &= ~PG_P;
}
void as_destroy(as_t *as) {
    for (int k = 0; k < as->npriv; k++) mm_pages_free_o(as->priv[k].pt, 1, as->owner);
    as->npriv = 0;
    for (int g = 0; g < 4; g++) if (as->pd[g]) { mm_pages_free_o(as->pd[g], 1, as->owner); as->pd[g] = 0; }
    if (as->pdpt) mm_pages_free_o(as->pdpt, 1, as->owner);
    if (as->dir) mm_pages_free_o(as->dir, 1, as->owner);
    as->dir = 0; as->pdpt = 0;
}

int pg_user_ok(u32 addr, u32 len, int write) {
    if (!len) return 1;
    if (!pg_enabled || addr + len < addr) return 0;
    pg_ent_t *dir = pg_cur_dir ? pg_cur_dir : pg_dir;
    for (u32 a = addr & ~0xFFFu; a < addr + len; a += 4096u) {
        pg_ent_t *e = pg_pte_in(dir, a);
        if (!e || (*e & (PG_P | PG_US)) != (PG_P | PG_US) || (write && !(*e & PG_RW))) return 0;
        if (a + 4096u < a) break;
    }
    return 1;
}
#endif
