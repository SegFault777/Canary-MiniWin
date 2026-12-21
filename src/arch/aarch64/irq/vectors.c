/* SPDX-License-Identifier: GPL-3.0-only */
/* vectors.c (AArch64) -- exception vectors, the fault report, and the timer tick: what arch/i386/irq/fatal.c and timer.c are on a PC (1.1-alpha-15-x, GICv3 and ACPI-found addresses in -y).
 *
 * Faults go to cpu_fault() (arch/i386/irq/fatal.c), the same error screen the x86 kernels show, in the 13-word frame that code expects: the vector slot says what happened in x86 terms
 * (14 = a memory abort, 6 = anything else) and the error slot holds the syndrome (ESR_EL1); the instruction address is the one the CPU was executing.
 * The tick is the ARM generic timer's physical timer (a private peripheral interrupt, 30 on every machine this was written against, but read from the GTDT) every millisecond, which is what the PIT's
 * 1000.15 Hz is on a PC. It reaches the CPU through the interrupt controller the MADT describes -- GICv2 (a distributor and a CPU interface in memory) or GICv3 (a distributor, one redistributor per CPU in
 * memory, and the CPU interface in system registers) -- whose addresses come from a64_platform_init(). The steps follow the GIC architecture specifications; a step the hardware can refuse (waking the
 * redistributor) is waited for with a time limit and reported if it does not happen, never waited for forever. */
#ifdef MW_AARCH64
#include "arch/aarch64/boot/platform.h"
#include "arch/i386/cpu/delay.h"
#include "arch/i386/irq/fatal.h"
#include "arch/i386/irq/timer.h"
#include "drivers/serial/serial.h"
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

static inline void w32(unsigned long a, u32 v) { *(volatile u32 *)a = v; }
static inline u32 r32(unsigned long a) { return *(volatile u32 *)a; }
static u32 a64_tick_reload;
static int a64_v3;

static void a64_rearm(void) {
    __asm__ volatile ("msr cntp_tval_el0, %0\n msr cntp_ctl_el0, %1\n isb" : : "r"((u64)a64_tick_reload), "r"(1ull) : "memory");
}

/* ---- GICv3 CPU interface: system registers (ICC_*) ---- */
#define ICC_SRE   "S3_0_C12_C12_5"
#define ICC_PMR   "S3_0_C4_C6_0"
#define ICC_BPR1  "S3_0_C12_C12_3"
#define ICC_IGRP1 "S3_0_C12_C12_7"
#define ICC_IAR1  "S3_0_C12_C12_0"
#define ICC_EOIR1 "S3_0_C12_C12_1"

static u32 a64_ack(void) {
    if (a64_v3) { u64 v; __asm__ volatile ("mrs %0, " ICC_IAR1 : "=r"(v)); return (u32)v; }
    return r32(a64_gicc + 0x0C);
}
static void a64_eoi(u32 iar) {
    if (a64_v3) __asm__ volatile ("msr " ICC_EOIR1 ", %0\n isb" : : "r"((u64)iar) : "memory");
    else w32(a64_gicc + 0x10, iar);
}

__attribute__((used)) void a64_irq_c(void) {
    u32 iar = a64_ack(), id = iar & 0xFFFFFFu;
    if (id >= 1020u) return;                                   /* spurious: nothing to acknowledge */
    if (id == a64_timer_irq) {
        a64_rearm();
        mw_irq_ticks++;
        (void)mw_time_us();                                    /* (keeps the 32-bit counter deltas of the time base from wrapping unseen) */
        (void)mwrs_sched_tick();                               /* (no programs run here, so there is nobody to preempt) */
    }
    a64_eoi(iar);
}

static u64 a64_counter(void) { u64 v; __asm__ volatile ("isb\n mrs %0, cntpct_el0" : "=r"(v)); return v; }

/* GICv2: distributor + CPU interface in memory. */
static int gic2_init(void) {
    w32(a64_gicd + 0x000, 0);
    w32(a64_gicd + 0x400 + (a64_timer_irq & ~3u), 0x80808080u);                   /* priorities of the four interrupts around ours */
    w32(a64_gicd + 0x100, 1u << (a64_timer_irq & 31u));                           /* set-enable (interrupts 0..31 are in register 0) */
    w32(a64_gicd + 0x000, 1);
    w32(a64_gicc + 0x004, 0xFF);                                                  /* priority mask: everything */
    w32(a64_gicc + 0x000, 1);
    return 1;
}

/* GICv3: find this CPU's redistributor, wake it, enable the interrupt in its SGI/PPI frame, open the CPU interface. */
static int gic3_init(void) {
    u64 sre; __asm__ volatile ("mrs %0, " ICC_SRE : "=r"(sre));
    __asm__ volatile ("msr " ICC_SRE ", %0\n isb" : : "r"(sre | 1ull));                                // system register interface on
    __asm__ volatile ("mrs %0, " ICC_SRE : "=r"(sre));
    if (!(sre & 1ull)) { serial_puts("[GIC] the system register interface cannot be enabled\n"); return 0; }
    w32(a64_gicd + 0x000, (1u << 4) | (1u << 1));                                  // ARE_NS, EnableGrp1NS
    u64 mpidr; __asm__ volatile ("mrs %0, mpidr_el1" : "=r"(mpidr));
    u32 aff = (u32)((mpidr & 0xFFFFFFull) | ((mpidr >> 8) & 0xFF000000ull));       // Aff3.Aff2.Aff1.Aff0 as GICR_TYPER holds them
    unsigned long rd = 0; unsigned long p = a64_gicr, end = a64_gicr + (a64_gicr_len ? a64_gicr_len : 0x20000ul * 8);
    for (; p + 0x20000ul <= end; p += 0x20000ul) {                                  // each CPU has a 128 KB frame: RD (64 KB) and SGI (64 KB)
        u32 typer_lo = r32(p + 0x08), typer_hi = r32(p + 0x0C);
        if (typer_hi == aff) { rd = p; break; }
        if (typer_lo & 0x10u) break;                                               // Last: no more redistributors
    }
    if (!rd) { serial_puts("[GIC] no redistributor for this CPU\n"); return 0; }
    u32 waker = r32(rd + 0x14);
    w32(rd + 0x14, waker & ~2u);                                                    // ProcessorSleep = 0
    u64 t0 = a64_counter(), frq; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(frq));
    while (r32(rd + 0x14) & 4u) {                                                   // ChildrenAsleep: wait for it to clear, for at most a second
        if (a64_counter() - t0 > frq) { serial_puts("[GIC] the redistributor did not wake up\n"); return 0; }
    }
    unsigned long sgi = rd + 0x10000ul;
    w32(sgi + 0x080, r32(sgi + 0x080) | (1u << (a64_timer_irq & 31u)));             // group 1
    w32(sgi + 0x400 + (a64_timer_irq & ~3u), 0x80808080u);
    w32(sgi + 0x100, 1u << (a64_timer_irq & 31u));                                  // set-enable
    __asm__ volatile ("msr " ICC_PMR ", %0\n msr " ICC_BPR1 ", %1\n msr " ICC_IGRP1 ", %1\n isb" : : "r"(0xFFull), "r"(1ull) : "memory");   // (BPR1 = 1: the value does not matter with one priority)
    return 1;
}

void timer_irq_init(void) {
    u64 frq; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(frq));
    if (frq < 1000000ull) { serial_puts("[TIMER] the counter frequency is not set (cntfrq_el0 = 0): no tick\n"); return; }
    a64_tick_reload = (u32)(frq / 1000u);
    u32 fl = irq_save();
    a64_v3 = (a64_gic_version == 3);
    int ok = a64_v3 ? gic3_init() : gic2_init();
    if (ok) {
        pit_reload = MW_TIMER_RELOAD;
        a64_rearm();
        mw_timer_on = 1;
    }
    serial_puts("[GIC] version "); serial_put_dec(a64_gic_version); serial_puts(ok ? ", tick on interrupt " : ", NO tick (init failed), interrupt "); serial_put_dec(a64_timer_irq); serial_puts("\n");
    irq_restore(fl);
    if (ok) {
        mw_irq_enable();
        /* Verify, do not assume: wait 50 ms by the counter and see that the interrupt really came about that many times. A controller that accepts every register write and delivers nothing -- or a
         * firmware that left the interrupt routed elsewhere -- must not leave the kernel waiting for a tick that never comes. */
        u32 t0 = mw_irq_ticks; u64 c0 = a64_counter();
        while (a64_counter() - c0 < frq / 20u) { }
        u32 n = mw_irq_ticks - t0;
        serial_puts("[TIMER] tick check: "); serial_put_dec(n); serial_puts(" interrupts in 50 ms\n");
        if (n < 25u || n > 100u) { serial_puts("[TIMER] the tick does not run at 1 kHz: preemption stays off\n"); mw_timer_on = 0; }
    }
}
void mw_isr_timer(void) { }
void mw_isr_spurious(void) { }
#endif
