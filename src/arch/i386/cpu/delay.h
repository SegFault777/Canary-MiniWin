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
extern u32 mw_kpreempts;
extern volatile int mw_kpreempt_ok;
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

/* 1.1-alpha-15-y: a real clock, and waits that are measured in time -------------------------------------------------------------------------------------------------------------------------------
 * The PIT above is the 8254 of 1981: the PCs the kernel runs on have it only because a chipset keeps one for compatibility, and a machine that follows Intel's legacy-free design does not. The
 * firmware tells us what the machine has to measure time with (ACPI: the HPET table, the FADT's power-management timer; the CPU itself on ARM), and mw_timebase_init() -- called once the ACPI tables are
 * read -- picks the first of: the ARM generic counter, the HPET, the ACPI PM timer, and otherwise stays on the PIT. It checks that the clock it chose really counts, and says which it took on the serial port.
 *   mw_time_us()   microseconds since mw_timebase_init() (or 0 on the PIT fallback: use the millisecond tick there); must be called at least every few seconds to stay right across the counter's wrap --
 *                  the timer interrupt does it every millisecond
 *   mw_delay_us()  wait at least this long (a hardware manual says "at least 10 ms": this is how it is kept)
 *   MW_WAIT_US(cond, us)   re-evaluate `cond` until it is true (result 1) or `us` microseconds have passed (result 0) -- the form every "wait for the device" loop should take instead of counting iterations,
 *                          because an iteration count is a speed test of the CPU: three million `pause`s are a few milliseconds on one machine and half a second on another. */
void mw_timebase_init(void);
u64 mw_time_us(void);
void mw_delay_us(u32 us);
int mw_timebase_ready(void);
const char *mw_timebase_name(void);
u32 mw_timebase_hz(void);
#define MW_WAIT_US(cond, us) ({ int mw_ok_ = 0; u64 mw_t0_ = mw_time_us(); u32 mw_n_ = 0; \
        for (;;) { if (cond) { mw_ok_ = 1; break; } \
                   if (mw_timebase_ready() ? (mw_time_us() - mw_t0_ >= (u64)(us)) : (++mw_n_ > (us))) break; \
                   if (!mw_timebase_ready()) delay_us_pit_(1); } \
        mw_ok_; })
void delay_us_pit_(u32 us);       /* (the PIT-only fallback of the above; not for direct use) */
#endif
