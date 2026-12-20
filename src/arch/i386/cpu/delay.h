/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DELAY_H
#define DELAY_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"

/* delay.h -- wall-clock waits from the PIT (the 8254 timer), for hardware that has to be given time: a floppy motor spinning
 * up, a head settling. Channel 0 is left by the BIOS free-running as a 16-bit down-counter at 1,193,182 Hz (mode 3, reload
 * 65536); latching and reading it never disturbs it, so this works with interrupts off and under any hypervisor. Waits
 * accumulate elapsed ticks, so they stay correct across the counter's wrap-around. */
/* 1.1-alpha-15: channel 0 is the scheduler's tick (arch/i386/irq/timer.h): once it is programmed the counter runs 1193 .. 1 (1 kHz) instead of
 * 65535 .. 0, so every user of the counter takes the reload value from here. `mw_irq_ticks` counts the timer interrupts (milliseconds, 1.00015
 * of them: 1,193,182 / 1193); it only advances while interrupts are on. */
extern u32 pit_reload;
extern volatile u32 mw_irq_ticks;
extern u32 mw_preempts;
extern int mw_timer_on;
static inline u32 pit_delta(u16 last, u16 now) {          /* ticks elapsed from `last` to `now` (it counts DOWN, and wraps at the reload value) */
    return last >= now ? (u32)(last - now) : (u32)last + pit_reload - now;
}
#ifdef MW_AARCH64
u16 pit_read(void);                            /* 1.1-alpha-15-w: no PIT here: the generic timer's counter, scaled to the PIT's 1,193,182 Hz and made to count down like it (delay.c) */
#else
static inline u16 pit_read(void) {
    outb(0x43, 0x00);                          /* latch channel 0's count */
    u16 lo = inb(0x40);
    u16 hi = inb(0x40);
    return (u16)(lo | (hi << 8));
}
#endif
void delay_ms(u32 ms);
#endif
