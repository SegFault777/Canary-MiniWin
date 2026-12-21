/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_KERNEL_CPU_H
#define MW_KERNEL_CPU_H
#include "kernel/types.h"

/* include/kernel/cpu.h -- the handful of CPU instructions the portable parts of the kernel use (1.1-alpha-15-w): a cycle counter, CPUID, interrupts on, a memory barrier for DMA,
 * a hardware random number. x86 and x86-64 have all of them; AArch64 has the counter (CNTVCT_EL0, the one the generic timer runs from), interrupts and barriers, and answers "none"
 * to CPUID and RDRAND (the callers already handle machines without them). */
#ifdef MW_AARCH64
static inline void mw_rdtsc(u32 *lo, u32 *hi) { u64 v; __asm__ volatile ("isb\n mrs %0, cntvct_el0" : "=r"(v) : : "memory"); *lo = (u32)v; *hi = (u32)(v >> 32); }
static inline void mw_cpuid(u32 leaf, u32 sub, u32 *a, u32 *b, u32 *c, u32 *d) { (void)leaf; (void)sub; *a = *b = *c = *d = 0; }
static inline void mw_irq_enable(void) { __asm__ volatile ("msr daifclr, #2" : : : "memory"); }
static inline void mw_dma_barrier(void) { __asm__ volatile ("dsb sy" : : : "memory"); }
static inline int mw_rdrand(u32 *r) { (void)r; return 0; }
static inline void mw_cpu_relax(void) { __asm__ volatile ("yield"); }
static inline void mw_cpu_halt(void) { __asm__ volatile ("wfe"); }
static inline void mw_irq_disable(void) { __asm__ volatile ("msr daifset, #2" : : : "memory"); }
/* PSCI (the firmware interface for power): function id in x0; QEMU's virt reaches it with HVC when the CPU runs at EL1 */
extern int a64_psci_hvc;                        /* from the FADT (arch/aarch64/boot/platform.c): 1 = HVC, 0 = SMC */
static inline void mw_psci(u32 fn) {
    register u64 x0 __asm__("x0") = fn;
    if (a64_psci_hvc) __asm__ volatile ("hvc #0" : "+r"(x0) : : "x1", "x2", "x3", "memory");
    else __asm__ volatile ("smc #0" : "+r"(x0) : : "x1", "x2", "x3", "memory");
}
#else
static inline void mw_rdtsc(u32 *lo, u32 *hi) { __asm__ volatile ("rdtsc" : "=a"(*lo), "=d"(*hi)); }
static inline void mw_cpuid(u32 leaf, u32 sub, u32 *a, u32 *b, u32 *c, u32 *d) { __asm__ volatile ("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "0"(leaf), "2"(sub)); }
static inline void mw_irq_enable(void) { __asm__ volatile ("sti" : : : "memory"); }
static inline void mw_dma_barrier(void) { __asm__ volatile ("" : : : "memory"); }         /* x86 keeps stores in order, and DMA is cache-coherent: a compiler barrier is the whole job */
static inline int mw_rdrand(u32 *r) { u8 ok; __asm__ volatile ("rdrand %0; setc %1" : "=r"(*r), "=qm"(ok) : : "cc"); return ok; }
static inline void mw_cpu_relax(void) { __asm__ volatile ("pause"); }
static inline void mw_cpu_halt(void) { __asm__ volatile ("hlt"); }
static inline void mw_irq_disable(void) { __asm__ volatile ("cli" : : : "memory"); }
#endif
#endif
