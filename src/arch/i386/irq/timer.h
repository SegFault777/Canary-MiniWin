/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_ARCH_I386_IRQ_TIMER_H
#define MW_ARCH_I386_IRQ_TIMER_H

/* arch/i386/irq/timer.h -- the scheduler's clock (1.1-alpha-15): the 8259 interrupt controller moved out of the way of the CPU exceptions, the PIT's
 * channel 0 at 1 kHz as the only interrupt source, and the handler that charges the running program and PREEMPTS it.
 *
 * WHAT CAN BE INTERRUPTED. Interrupts are on everywhere except inside an interrupt gate (the int 0x80 system calls and the CPU exceptions clear IF
 * on entry and the `iret` that returns to the program puts it back). The handler is short and touches nothing but the scheduler's table (Rust,
 * src/kernel/sched) and a few counters, and the main loop wraps its own scheduler calls in irq_save()/irq_restore(), so the kernel is NOT
 * re-entered -- an interrupt that arrives in kernel code just counts the tick and returns. Only a RING-3 program is taken off the CPU: when its
 * quantum is used up the handler yields to the desktop exactly like the program would have by calling present(); the saved state is the interrupt
 * frame on the program's own kernel stack. A ring-0 program (and the kernel itself) still hands the CPU back only at its own call points.
 *
 * Needs: delay.h (pit_reload, mw_irq_ticks), io.h (irq_save), fatal.h (idt_gates), progwin.h (pw_cur, pw_yield), rust.h (included by progwin.h). */


#define MW_TIMER_RELOAD 1193u                      /* 1,193,182 Hz / 1193 = 1000.15 Hz */


extern void mw_isr_timer(void);
extern void mw_isr_spurious(void);
__asm__ (
    ".text\n"
    ".globl mw_isr_timer\n"
    "mw_isr_timer:\n"
    "    pushal\n"
    "    cld\n"
    "    pushl %ds\n"
    "    pushl %es\n"
    "    movw $0x10, %ax\n"
    "    movw %ax, %ds\n"
    "    movw %ax, %es\n"
    "    movl %esp, %eax\n"
    "    pushl %eax\n"                             /* -> es ds edi esi ebp esp ebx edx ecx eax eip cs eflags [esp ss] */
    "    call mw_timer_irq_c\n"
    "    addl $4, %esp\n"
    "    popl %es\n"                               /* whatever the interrupted code had: the program's 0x33 or the kernel's 0x10 */
    "    popl %ds\n"
    "    popal\n"
    "    iret\n"
    ".globl mw_isr_spurious\n"
    "mw_isr_spurious:\n"                           /* IRQ7 / IRQ15 raised and gone again: no EOI, nothing to do */
    "    iret\n"
);

/* The tick. Not static: the stub above calls it. */
__attribute__((used)) void mw_timer_irq_c(u32 *f) {
    outb(0x20, 0x20);                              /* end of interrupt FIRST: if we switch away below, the PIC must not stay blocked */
    mw_irq_ticks++;
    int expired = mwrs_sched_tick();
    if (expired && (f[11] & 3u) == 3u && pw_cur && pw.sid >= 0 && !pw.fullscreen) {      /* ring 3 was running and its quantum is used up */
        mw_preempts++;
        pw_yield();                                /* back to the desktop; the program continues from here, on its own stack, when it is next resumed */
    }
}

static void timer_irq_init(void) {
    u32 cs;
    __asm__ volatile ("movl %%cs, %0" : "=r"(cs));
    u32 a = (u32)(unsigned long)mw_isr_timer, s = (u32)(unsigned long)mw_isr_spurious;
    idt_gates[0x20].lo = (a & 0xFFFFu) | ((cs & 0xFFFFu) << 16); idt_gates[0x20].hi = (a & 0xFFFF0000u) | 0x8E00u;
    idt_gates[0x27].lo = (s & 0xFFFFu) | ((cs & 0xFFFFu) << 16); idt_gates[0x27].hi = (s & 0xFFFF0000u) | 0x8E00u;
    idt_gates[0x2F].lo = idt_gates[0x27].lo; idt_gates[0x2F].hi = idt_gates[0x27].hi;
    u32 fl = irq_save();
    outb(0x20, 0x11); outb(0xA0, 0x11);            /* the two 8259s: ICW1 (init, ICW4 follows) ... */
    outb(0x21, 0x20); outb(0xA1, 0x28);            /* ... ICW2: IRQ0-7 -> vectors 0x20-0x27, IRQ8-15 -> 0x28-0x2F (the BIOS left them on top of the CPU exceptions) */
    outb(0x21, 0x04); outb(0xA1, 0x02);            /* ... ICW3: the slave sits on IRQ2 */
    outb(0x21, 0x01); outb(0xA1, 0x01);            /* ... ICW4: 8086 mode */
    outb(0x21, 0xFE); outb(0xA1, 0xFF);            /* every line masked except IRQ0: the keyboard, mouse and disks are polled */
    outb(0x43, 0x34);                              /* channel 0, lobyte/hibyte, mode 2 (rate generator) */
    outb(0x40, (u8)(MW_TIMER_RELOAD & 0xFFu)); outb(0x40, (u8)(MW_TIMER_RELOAD >> 8));
    pit_reload = MW_TIMER_RELOAD;
    mw_timer_on = 1;
    irq_restore(fl);
    __asm__ volatile ("sti" : : : "memory");
}

#endif
