/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_ARCH_I386_IRQ_TIMER_H
#define MW_ARCH_I386_IRQ_TIMER_H

/* arch/i386/irq/timer.h -- the scheduler's clock (1.1-alpha-15): the 8259 interrupt controller moved out of the way of the CPU exceptions, the PIT's
 * channel 0 at 1 kHz as the only interrupt source, and the handler that charges the running program and PREEMPTS it.
 *
 * WHAT CAN BE INTERRUPTED. Interrupts are on everywhere except inside an interrupt gate (the int 0x80 system calls and the CPU exceptions clear IF
 * on entry and the `iret` that returns to the program puts it back). The handler is short and touches nothing but the scheduler's table (Rust,
 * src/kernel/sched) and a few counters, and the main loop wraps its own scheduler calls in irq_save()/irq_restore(), so the kernel is NOT
 * re-entered -- an interrupt that arrives in kernel code just counts the tick and returns. A RING-3 program is taken off the CPU when its quantum is
 * used up: the handler yields to the desktop exactly like the program would have by calling present(); the saved state is the interrupt frame on the
 * program's own kernel stack. A ring-0 program (and the desktop's own code) still hands the CPU back only at its own call points.
 *
 * KERNEL PREEMPTION (1.1-alpha-15-ab). Kernel code running for a program's system call is preempted too, but only inside a section marked with
 * mw_kpreempt_begin() / mw_kpreempt_end(). RULE for such a section: it touches nothing but what belongs to the calling program (its surface, its heap
 * pages, its kernel stack) and holds nothing -- the desktop and the other programs run in the middle of it, and `kill` or the close button may end
 * the program there, so the section may never be finished. Code that uses shared state (files and disks, the allocator's tables, the font cache,
 * the clipboard, the network) must stay outside until it has a lock of its own.
 *
 * Needs: delay.h (pit_reload, mw_irq_ticks), io.h (irq_save), fatal.h (idt_gates), progwin.h (pw_cur, pw_yield), rust.h (included by progwin.h). */

#include "arch/i386/cpu/delay.h"

#define MW_TIMER_RELOAD 1193u                      /* 1,193,182 Hz / 1193 = 1000.15 Hz */

extern void mw_isr_timer(void);
extern void mw_isr_spurious(void);

void timer_irq_init(void);

/* Only for a system call of a ring-3 program (the interrupt gate has IF = 0, and it is 0 again after _end). Sections do not nest. */
static inline void mw_kpreempt_begin(void) {
#ifndef MW_AARCH64
    mw_kpreempt_ok = 1; __asm__ volatile ("sti" : : : "memory");
#endif
}
static inline void mw_kpreempt_end(void) {
#ifndef MW_AARCH64
    __asm__ volatile ("cli" : : : "memory"); mw_kpreempt_ok = 0;
#endif
}

#endif
