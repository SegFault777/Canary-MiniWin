/* SPDX-License-Identifier: GPL-3.0-only */
/* delay.c -- the definitions of arch/i386/cpu/delay.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "arch/i386/cpu/delay.h"
#include "kernel/types.h"

/* delay.h -- wall-clock waits from the PIT (the 8254 timer), for hardware that has to be given time: a floppy motor spinning
 * up, a head settling. Channel 0 is left by the BIOS free-running as a 16-bit down-counter at 1,193,182 Hz (mode 3, reload
 * 65536); latching and reading it never disturbs it, so this works with interrupts off and under any hypervisor. Waits
 * accumulate elapsed ticks, so they stay correct across the counter's wrap-around. */
/* 1.1-alpha-15: channel 0 is the scheduler's tick (arch/i386/irq/timer.h): once it is programmed the counter runs 1193 .. 1 (1 kHz) instead of
 * 65535 .. 0, so every user of the counter takes the reload value from here. `mw_irq_ticks` counts the timer interrupts (milliseconds, 1.00015
 * of them: 1,193,182 / 1193); it only advances while interrupts are on. */
u32 pit_reload = 65536u;

volatile u32 mw_irq_ticks = 0;

u32 mw_preempts = 0;                        /* times the timer took the CPU from a ring-3 program (shown by `ps`) */

int mw_timer_on = 0;

#ifdef MW_AARCH64
u16 pit_read(void) {
    u64 cnt, frq; __asm__ volatile ("mrs %0, cntvct_el0\n mrs %1, cntfrq_el0" : "=r"(cnt), "=r"(frq));
    u64 t = (cnt / frq) * 1193182ull + ((cnt % frq) * 1193182ull) / frq;                 /* PIT ticks since the counter started (no 128-bit maths: there is no libgcc here) */
    return (u16)(pit_reload - 1u - (u32)(t % pit_reload));
}
#endif
void delay_ms(u32 ms) {
    u32 want = ms * 1193u + ms / 5u;           /* ticks: ms * 1193.18 */
    u32 got = 0;
    u16 last = pit_read();
    while (got < want) {
        u16 now = pit_read();
        got += pit_delta(last, now);           /* it counts DOWN */
        last = now;
    }
}

