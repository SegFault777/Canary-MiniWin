/* SPDX-License-Identifier: GPL-3.0-only */
/* delay.c -- the definitions of arch/i386/cpu/delay.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "arch/i386/cpu/delay.h"
#include "kernel/types.h"
#include "kernel/cpu.h"
#include "platform/acpi/tables.h"
#include "drivers/serial/serial.h"

/* delay.h -- wall-clock waits from the PIT (the 8254 timer), for hardware that has to be given time: a floppy motor spinning
 * up, a head settling. Channel 0 is left by the BIOS free-running as a 16-bit down-counter at 1,193,182 Hz (mode 3, reload
 * 65536); latching and reading it never disturbs it, so this works with interrupts off and under any hypervisor. Waits
 * accumulate elapsed ticks, so they stay correct across the counter's wrap-around. */
/* 1.1-alpha-15: channel 0 is the scheduler's tick (arch/i386/irq/timer.h): once it is programmed the counter runs 1193 .. 1 (1 kHz) instead of
 * 65535 .. 0, so every user of the counter takes the reload value from here. `mw_irq_ticks` counts the timer interrupts (milliseconds, 1.00015
 * of them: 1,193,182 / 1193); it only advances while interrupts are on. */
u32 pit_reload = 65536u;

volatile u32 mw_irq_ticks = 0;

u32 mw_preempts = 0;                        /* times the timer took the CPU from a program (shown by `ps`) */
u32 mw_kpreempts = 0;                       /* ... of those, times it was running kernel code for a system call (1.1-alpha-15-ab) */
volatile int mw_kpreempt_ok = 0;            /* 1 inside a preemptible section (arch/i386/irq/timer.h) */

int mw_timer_on = 0;

#ifdef MW_AARCH64
u16 pit_read(void) {
    u64 cnt, frq; __asm__ volatile ("mrs %0, cntvct_el0\n mrs %1, cntfrq_el0" : "=r"(cnt), "=r"(frq));
    u64 t = (cnt / frq) * 1193182ull + ((cnt % frq) * 1193182ull) / frq;                 /* PIT ticks since the counter started (no 128-bit maths: there is no libgcc here) */
    return (u16)(pit_reload - 1u - (u32)(t % pit_reload));
}
#endif
void delay_us_pit_(u32 us) {                  /* the PIT fallback: in chunks, so the tick count cannot overflow */
    while (us) {
        u32 chunk = us > 1000000u ? 1000000u : us;
        u32 want = chunk + chunk / 5u + (chunk * 193u) / 1000u + 1u;   /* ticks: us * 1.193182 */
        u32 got = 0;
        u16 last = pit_read();
        while (got < want) {
            u16 now = pit_read();
            got += pit_delta(last, now);           /* it counts DOWN */
            last = now;
        }
        us -= chunk;
    }
}

/* ---- the time base -------------------------------------------------------------------------------------------------------------------------------------------------------------------------- */
enum { TB_NONE = 0, TB_ARM, TB_HPET, TB_PM };
static int tb_src = TB_NONE;
static u32 tb_last, tb_mask = 0xFFFFFFFFu, tb_mul, tb_hz;
static u64 tb_acc;                            /* microseconds in 32.32 fixed point */
static unsigned long tb_hpet;
static u32 tb_pm_port;

static u64 div64_32(u64 n, u32 d) {           /* no libgcc here: a plain shift-and-subtract long division (used a few times, at start-up) */
    u64 q = 0, r = 0;
    for (int i = 63; i >= 0; i--) { r = (r << 1) | ((n >> i) & 1u); if (r >= d) { r -= d; q |= (u64)1 << i; } }
    return q;
}

static u32 tb_raw(void) {
    switch (tb_src) {
#ifdef MW_AARCH64
        case TB_ARM: { u64 v; __asm__ volatile ("isb\n mrs %0, cntpct_el0" : "=r"(v)); return (u32)v; }
#else
        case TB_HPET: return *(volatile u32 *)(tb_hpet + 0xF0);                     /* the main counter's low half: only differences of it are used */
        case TB_PM: return inl((u16)tb_pm_port);
#endif
        default: return 0;
    }
}

u64 mw_time_us(void) {
    if (!tb_src) return 0;
    u32 fl = irq_save();
    u32 raw = tb_raw();
    u32 delta = (raw - tb_last) & tb_mask;
    tb_last = raw;
    tb_acc += (u64)delta * tb_mul;
    u64 us = tb_acc >> 32;
    irq_restore(fl);
    return us;
}
int mw_timebase_ready(void) { return tb_src != TB_NONE; }
u32 mw_timebase_hz(void) { return tb_hz; }
const char *mw_timebase_name(void) {
    switch (tb_src) { case TB_ARM: return "ARM generic counter"; case TB_HPET: return "HPET"; case TB_PM: return "ACPI PM timer"; default: return "PIT (8254)"; }
}

static int tb_use(int src, u32 hz, u32 mask) {
    if (hz < 1000000u) return 0;                                                       // (the multiplier would not fit 32 bits)
    tb_src = src; tb_hz = hz; tb_mask = mask; tb_mul = (u32)div64_32((u64)1000000u << 32, hz); tb_acc = 0; tb_last = tb_raw();
    return 1;
}

/* Does the clock count? Two reads at least 2 ms apart by the old clock (the PIT, if it is there) or after a bounded spin (if it is not) must differ. */
static int tb_counts(void) {
    u32 a = tb_raw(), n = 0;
    while (n < 4000000u && tb_raw() == a) n++;
    return tb_raw() != a;
}

void mw_timebase_init(void) {
    const acpi_info_t *a = acpi_info();
    tb_src = TB_NONE;
#ifdef MW_AARCH64
    u64 frq; __asm__ volatile ("mrs %0, cntfrq_el0" : "=r"(frq));
    if (frq >= 1000000ull && frq <= 0xFFFFFFFFull && tb_use(TB_ARM, (u32)frq, 0xFFFFFFFFu) && tb_counts()) { /* fine */ }
    else { tb_src = TB_NONE; serial_puts("[TIME] the ARM counter frequency is not set: delays stay on the (emulated) PIT\n"); }
#else
    if (a->has_hpet && a->hpet_base && a->hpet_base < 0xFFFFF000ull) {
        unsigned long b = (unsigned long)a->hpet_base;
        u32 period_fs = *(volatile u32 *)(b + 4);                                       // femtoseconds per tick, at most 100 ns by the specification
        if (period_fs >= 1000u && period_fs <= 100000000u) {
            *(volatile u32 *)(b + 0x10) |= 1u;                                          // ENABLE_CNF: the firmware may have left the counter stopped
            tb_hpet = b;
            u32 hz = (u32)div64_32(1000000000000000ull, period_fs);
            if (tb_use(TB_HPET, hz, 0xFFFFFFFFu) && tb_counts()) goto chosen;
            tb_src = TB_NONE;
        }
        serial_puts("[TIME] the HPET is not usable (bad period or it does not count)\n");
    }
    if (a->pm_tmr_port && a->pm_tmr_port < 0x10000u) {
        tb_pm_port = a->pm_tmr_port;
        if (tb_use(TB_PM, 3579545u, a->pm_tmr_32 ? 0xFFFFFFFFu : 0x00FFFFFFu) && tb_counts()) goto chosen;
        tb_src = TB_NONE;
        serial_puts("[TIME] the ACPI PM timer does not count\n");
    }
#endif
chosen:
    serial_puts("[TIME] time base: "); serial_puts(mw_timebase_name());
    if (tb_src) { serial_puts(", "); serial_put_dec(tb_hz); serial_puts(" Hz"); }
    serial_puts("\n");
}

void mw_delay_us(u32 us) {
    if (!tb_src) { delay_us_pit_(us); return; }
    u64 t0 = mw_time_us();
    while (mw_time_us() - t0 < (u64)us) mw_cpu_relax();
}

void delay_ms(u32 ms) { mw_delay_us(ms * 1000u); }

