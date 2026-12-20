/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_AARCH64_PAGING_H
#define MW_AARCH64_PAGING_H
#include "kernel/types.h"

/* arch/aarch64/mm/paging.h -- the AArch64 side of arch/i386/mm/paging.h (1.1-alpha-15-w). The MMU is on (mmu.c: an identity map with the right memory types) but this kernel does not yet
 * guard pages, make its own image read-only, or give programs address spaces: the x86 paging features that rest on the 4 KB page tables of that architecture. So the promises are
 * kept the only honest way: paging_init() says "no", pg_enabled stays 0, and the address-space calls fail -- which is what the kernel already does on a PC whose paging could not
 * be set up. Programs (.MWP files) are x86 machine code and cannot run here anyway (apps/progwin.c refuses them). */
typedef u64 pg_ent_t;
#define PG_P   1ull                      /* (only so the shared code compiles: the calls below do nothing) */
#define PG_RW  2ull
#define PG_US  4ull
#define PG_PS  0x80ull
#define PG_SEL_UCODE 0x2Bu
#define PG_SEL_UDATA 0x33u
extern int  pg_enabled;
extern u32 pg_guards;
extern u32 pg_ro_pages;
int paging_init(void);
int paging_guard(void *addr);
void paging_unguard(void *addr);
#define PG_AS_PT_MAX 1
typedef struct { void *dir; int npriv; u32 owner; } as_t;
static inline int as_create(as_t *as, u32 owner) { as->dir = 0; as->npriv = 0; as->owner = owner; return 0; }
static inline int as_map_page(as_t *as, u32 virt, u32 phys, u32 flags) { (void)as; (void)virt; (void)phys; (void)flags; return 0; }
static inline int as_user_range(as_t *as, u32 addr, u32 bytes, int on) { (void)as; (void)addr; (void)bytes; (void)on; return 0; }
static inline void as_unmap(as_t *as, u32 addr) { (void)as; (void)addr; }
static inline void as_destroy(as_t *as) { as->dir = 0; }
static inline void as_enter(as_t *as) { (void)as; }
static inline void as_leave(void) { }
static inline int pg_user_ok(u32 addr, u32 len, int write) { (void)addr; (void)len; (void)write; return 0; }
static inline void pg_set_kstack(u32 top) { (void)top; }
#endif
