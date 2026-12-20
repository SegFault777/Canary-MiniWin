/* SPDX-License-Identifier: GPL-3.0-only */
/* vectors.c (AArch64) -- exception vectors, the fault report, and the timer tick (1.1-alpha-15-w): what arch/i386/irq/fatal.c and timer.c are on a PC.
 *
 * Faults go to cpu_fault() (arch/i386/irq/fatal.c), the same error screen the x86 kernels show, in the 13-word frame that code expects: the vector slot says what happened in x86 terms
 * (14 = a memory abort, 6 = anything else) and the error slot holds the syndrome (ESR_EL1); the instruction address is the one the CPU was executing.
 * The tick is the ARM generic timer's physical timer (interrupt 30, a "private peripheral interrupt") through QEMU's GICv2 -- distributor at 0x08000000, CPU interface at 0x08010000
 * (the default interrupt controller of `-machine virt` without KVM) -- every millisecond, which is what the PIT's 1000.15 Hz is on a PC. */
#ifdef MW_AARCH64
#include "arch/i386/cpu/delay.h"
#include "arch/i386/irq/fatal.h"
#include "arch/i386/irq/timer.h"
#include "kernel/cpu.h"
#include "kernel/rust.h"
#include "kernel/types.h"

extern char a64_vector_table[];
void a64_vectors_install(void) { __asm__ volatile ("msr vbar_el1, %0\n isb" : : "r"(a64_vector_table) : "memory"); }

__attribute__((used)) void a64_fault(u64 esr, u64 elr, const u64 *regs) {
    u32 f[13]; for (int i = 0; i < 13; i++) f[i] = 0;
    u32 ec = (u32)(esr >> 26) & 0x3F;
    f[0] = (u32)regs[0]; f[1] = (u32)regs[1]; f[2] = (u32)regs[29]; f[4] = (u32)regs[19]; f[5] = (u32)regs[2]; f[6] = (u32)regs[3]; f[7] = (u32)regs[4];
    f[8] = (ec == 0x24 || ec == 0x25 || ec == 0x20 || ec == 0x21) ? 14u : 6u;
    f[9] = (u32)esr; f[10] = (u32)elr; f[11] = 8; f[12] = 0;
    cpu_fault(f);
}

#define GICD 0x08000000ul
#define GICC 0x08010000ul
static inline void w32(unsigned long a, u32 v) { *(volatile u32 *)a = v; }
static inline u32 r32(unsigned long a) { return *(volatile u32 *)a; }
static u32 a64_tick_reload;

static void a64_rearm(void) {
    __asm__ volatile ("msr cntp_tval_el0, %0\n msr cntp_ctl_el0, %1\n isb" : : "r"((u64)a64_tick_reload), "r"(1ull) : "memory");
}

__attribute__((used)) void a64_irq_c(void) {
    u32 iar = r32(GICC + 0x0C), id = iar & 0x3FFu;
    if (id == 1023u) return;                                   /* spurious */
    if (id == 30u) {
        a64_rearm();
        mw_irq_ticks++;
        (void)mwrs_sched_tick();                               /* (no programs run here, so there is nobody to preempt) */
    }
    w32(GICC + 0x10, iar);                                     /* end of interrupt */
}

void timer_irq_init(void) {
    u64 frq; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(frq));
    a64_tick_reload = (u32)(frq / 1000u);
    u32 fl = irq_save();
    w32(GICD + 0x000, 0);
    w32(GICD + 0x400 + 28, 0x80808080u);                       /* priorities of interrupts 28..31 */
    w32(GICD + 0x100, (1u << 30));                             /* enable interrupt 30 (set-enable register 0) */
    w32(GICD + 0x000, 1);
    w32(GICC + 0x004, 0xFF);                                   /* priority mask: everything */
    w32(GICC + 0x000, 1);
    pit_reload = MW_TIMER_RELOAD;
    a64_rearm();
    mw_timer_on = 1;
    irq_restore(fl);
    mw_irq_enable();
}
void mw_isr_timer(void) { }
void mw_isr_spurious(void) { }
#endif
