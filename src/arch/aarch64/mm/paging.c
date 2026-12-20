/* SPDX-License-Identifier: GPL-3.0-only */
/* paging.c (AArch64) -- the definitions of arch/aarch64/mm/paging.h: see there. */
#ifdef MW_AARCH64
#include "arch/i386/mm/paging.h"
int  pg_enabled = 0;
u32 pg_guards = 0;
u32 pg_ro_pages = 0;
int paging_init(void) { return 0; }
int paging_guard(void *addr) { (void)addr; return 0; }
void paging_unguard(void *addr) { (void)addr; }
#endif
