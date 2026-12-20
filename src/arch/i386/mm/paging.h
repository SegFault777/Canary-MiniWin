/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_PAGING_H
#define MW_PAGING_H
#include "kernel/types.h"

/* paging.h -- x86 paging for the kernel (1.1-alpha-11).
 *
 * WHAT IT DOES TODAY. The CPU is switched to paged addressing with an IDENTITY map (virtual address = physical address), so no kernel
 * pointer, DMA buffer or device register changes -- but the pages are no longer all alike:
 *   - page 0 is NOT PRESENT: a null-pointer read or write (in the kernel or in a program) is a page fault, not a silent access to the
 *     BIOS data at 0;
 *   - the kernel's own code and constants (`_kernel_start` = MW_KERNEL_BASE up to `_ro_end`, linker/i386/link.ld) are READ-ONLY (CR0.WP makes ring 0 obey it too);
 *   - guard pages -- present in the address space but not mapped -- sit under the kernel stack and under the stack of every program that
 *     runs in a window, so a runaway recursion faults at the edge of the stack instead of eating whatever lies below it;
 *   - those faults are survivable: a program in a window that faults is stopped, its window closed, and the desktop carries on
 *     (apps/progwin.h's hook into cpu_fault, fatal.h). A stack overflow needs a stack to report itself on, which is exactly what has
 *     run out -- so a double fault (vector 8) is delivered through a TASK GATE to a TSS with a stack of its own.
 *
 * HOW THE MAP IS BUILT. RAM up to 1 GB is mapped with 4 KB pages (so single pages can be guarded or made read-only); everything else up
 * to 4 GB -- RAM beyond 1 GB, the video frame buffer, device registers (PCI BARs) -- with 4 MB pages (PSE), present and writable, with
 * the cache attributes left to the MTRRs as before paging. The page directory and tables come from mm.h (about 128 KB for 128 MB of RAM).
 *
 * WHAT IT DOES NOT DO, plainly: a program built the classic way still runs in ring 0, so it can write anywhere that is writable -- the
 * kernel's data, other windows' memory, the page tables themselves. A program built with --ring3 (1.1-alpha-14, src/arch/i386/context/ring3.h) is the
 * answer: every page here is supervisor-only (US = 0) EXCEPT the ones ring3.h hands to a program in ITS OWN directory (as_t below) -- its slot,
 * stack and heap blocks -- and it asks the kernel for things through `int 0x80` (the GDT's user segments 0x2B/0x33 and the TSS's esp0, built below).
 *
 * Needs: mm.h (page allocation), fatal.h (the IDT: gate 8 is replaced by the task gate), memmap.h (the stack). */

#ifdef MW_AARCH64
#include "arch/aarch64/mm/paging.h"           /* 1.1-alpha-15-w: the AArch64 kernel has the MMU on but no guard pages or address spaces yet */
#elif defined(MW_X86_64)
#include "arch/x86_64/mm/paging.h"           /* 1.1-alpha-15-w: the 64-bit kernel has its own tables, TSS and address spaces */
#else
#define PG_P   1u
#define PG_RW  2u
#define PG_US  4u
#define PG_PS  0x80u
#define PG_4K_LIMIT 0x40000000u          /* RAM below 1 GB gets 4 KB pages */

extern u32 *pg_dir;
extern u32 *pg_cur_dir;
extern int  pg_enabled;

extern u32 pg_guards;
extern u32 pg_ro_pages;

static inline void pg_invlpg(u32 a) { __asm__ volatile ("invlpg (%0)" : : "r"(a) : "memory"); }
static inline u32 *pg_pte(u32 a) {
    if (!pg_dir) return 0;
    u32 pde = pg_dir[a >> 22];
    if (!(pde & PG_P) || (pde & PG_PS)) return 0;                  /* a 4 MB page has no table to edit */
    return (u32 *)(pde & ~0xFFFu) + ((a >> 12) & 1023u);
}

/* Makes the 4 KB page at `addr` inaccessible (any touch faults). 1 = done; 0 = not possible (paging off, or the address is in a 4 MB page). */
int paging_guard(void *addr);
/* Gives it back (call this BEFORE freeing the memory: mm_page_alloc() clears pages it hands out, which would fault on a guard). */
void paging_unguard(void *addr);

/* ---------------------------------------------------------------- the double-fault task */
typedef struct {
    u32 link, esp0, ss0, esp1, ss1, esp2, ss2, cr3, eip, eflags, eax, ecx, edx, ebx, esp, ebp, esi, edi, es, cs, ss, ds, fs, gs, ldt;
    u16 trap, iomap;
} __attribute__((packed)) pg_tss_t;
extern pg_tss_t pg_tss_main;

#define PG_SEL_UCODE 0x2Bu                                         /* ring 3 (RPL 3) flat code, 4 GB */
#define PG_SEL_UDATA 0x33u                                         /* ring 3 flat data/stack */
#define PG_SEL_TSS_MAIN 0x18u
#define PG_SEL_TSS_DF   0x20u

/* Builds the tables and switches paging on. Returns 1 if it is on, 0 if it was left off (no PSE, not enough memory): the kernel then runs
 * exactly as before. Call after mm_init_boot() and idt_init(). */
int paging_init(void);

/* ---------------------------------------------------------------- an address space per program (1.1-alpha-14) */
/* Every ring-3 program gets a PAGE DIRECTORY of its own. It starts as a copy of the kernel's (pg_dir): the same identity map of the whole machine,
 * every page supervisor-only, so the kernel runs unchanged under any of them. What makes a program's directory different is a handful of PRIVATE page
 * tables (a copy of the shared table, taken the first time the program gets a page in that 4 MB region) in which the program's own pages are marked
 * user -- and, for the loader's slot (0x8F0000 .. 0x900000, the address every .MWP is linked for), mapped to pages that are THE PROGRAM'S ALONE: the
 * virtual address is the same in every program, the physical pages are not. That is what lets several programs run at once, and what makes another
 * program's memory (and the kernel's) simply not present, as far as a program is concerned.
 * The CPU's CR3 is switched to the program's directory while the program runs (and while the kernel serves its system calls) and back to the
 * kernel's whenever the desktop has the CPU (as_enter / as_leave, called by apps/progwin.h). pg_cur_dir says which one is live: the pointer checks
 * below (pg_user_ok) walk THAT one. */
#define PG_AS_PT_MAX 24                    /* private tables per program (each covers 4 MB of the address space) */
typedef struct {
    u32 *dir;
    struct { u32 idx; u32 *pt; } priv[PG_AS_PT_MAX];
    int npriv;
    u32 owner;                         /* the frame manager's owner number (mm.h): the directory and the private tables are charged to it */
} as_t;

static inline u32 *pg_pte_in(u32 *dir, u32 a) {
    if (!dir) return 0;
    u32 pde = dir[a >> 22];
    if (!(pde & PG_P) || (pde & PG_PS)) return 0;
    return (u32 *)(pde & ~0xFFFu) + ((a >> 12) & 1023u);
}
int as_create(as_t *as, u32 owner);

/* Maps the physical page `phys` at virtual `virt` in the program's space with `flags` (PG_P | PG_RW | PG_US ...). */
int as_map_page(as_t *as, u32 virt, u32 phys, u32 flags);
/* Gives (on = 1) or takes back (on = 0) the user bit of the identity-mapped pages of [addr, addr + bytes) in the program's space (the kernel's own table is not touched). */
int as_user_range(as_t *as, u32 addr, u32 bytes, int on);
void as_unmap(as_t *as, u32 addr);
void as_destroy(as_t *as);
static inline void as_enter(as_t *as) {
    if (!as->dir) return;
    pg_cur_dir = as->dir;
    __asm__ volatile ("movl %0, %%cr3" : : "r"((u32)(unsigned long)as->dir) : "memory");
}
static inline void as_leave(void) {
    if (!pg_enabled) return;
    pg_cur_dir = pg_dir;
    __asm__ volatile ("movl %0, %%cr3" : : "r"((u32)(unsigned long)pg_dir) : "memory");
}
/* Is every byte of [addr, addr + len) in present user pages of the live address space (writable ones if `write`)? len 0 is always fine. Ring 0 could
 * read anything, so this is the check that stops a program from handing the kernel a pointer into the kernel. */
int pg_user_ok(u32 addr, u32 len, int write);
static inline void pg_set_kstack(u32 top) { pg_tss_main.esp0 = top; }
#endif

#endif
