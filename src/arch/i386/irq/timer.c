/* SPDX-License-Identifier: GPL-3.0-only */
/* timer.c -- the definitions of arch/i386/irq/timer.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#ifdef MW_X86_64
#include "arch/x86_64/irq/apic.h"
#include "drivers/serial/serial.h"
#endif
#include "arch/i386/irq/timer.h"
#include "apps/progwin.h"
#include "arch/i386/cpu/delay.h"
#include "arch/i386/cpu/io.h"
#include "arch/i386/irq/fatal.h"
#include "kernel/rust.h"
#include "kernel/types.h"
#include "ui/window.h"

#ifndef MW_AARCH64                                  /* (the AArch64 tick is arch/aarch64/irq/vectors.c) */
#ifdef MW_X86_64
/* 1.1-alpha-15-w: the long-mode version. The CPU has pushed rip, cs, rflags (and rsp, ss when it came from ring 3). The C handler wants the 32-bit frame layout of the i386 kernel -- only the
 * cs slot (f[11]) is read -- so the stub builds a zeroed one with the real cs in it. 9 registers pushed + 8 bytes already there keeps the stack 16-byte aligned for the call. */
__asm__ (
    ".text\n"
    ".globl mw_isr_timer\n"
    "mw_isr_timer:\n"
    "    push %rax\n push %rcx\n push %rdx\n push %rsi\n push %rdi\n push %r8\n push %r9\n push %r10\n push %r11\n"
    "    cld\n"
    "    sub $64, %rsp\n"
    "    xor %eax, %eax\n"
    "    mov %rax, 0(%rsp)\n mov %rax, 8(%rsp)\n mov %rax, 16(%rsp)\n mov %rax, 24(%rsp)\n mov %rax, 32(%rsp)\n mov %rax, 40(%rsp)\n mov %rax, 48(%rsp)\n"
    "    mov 64+72+8(%rsp), %rax\n"                 /* the saved cs */
    "    mov %eax, 44(%rsp)\n"                       /* f[11] */
    "    mov %rsp, %rdi\n"
    "    call mw_timer_irq_c\n"
    "    add $64, %rsp\n"
    "    pop %r11\n pop %r10\n pop %r9\n pop %r8\n pop %rdi\n pop %rsi\n pop %rdx\n pop %rcx\n pop %rax\n"
    "    iretq\n"
    ".globl mw_isr_spurious\n"
    "mw_isr_spurious:\n"
    "    iretq\n"
);
#else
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

#endif

/* The tick. Not static: the stub above calls it. */
__attribute__((used)) void mw_timer_irq_c(u32 *f) {
#ifdef MW_X86_64
    if (apic_on) apic_eoi(); else
#endif
    outb(0x20, 0x20);                              /* end of interrupt FIRST: if we switch away below, the PIC must not stay blocked */
    mw_irq_ticks++;
    (void)mw_time_us();                            /* (keeps the time base's 32-bit counter deltas from wrapping unseen) */
    int expired = mwrs_sched_tick();
    int user = (f[11] & 3u) == 3u;
    if (expired && (user || mw_kpreempt_ok) && pw_cur && pw.sid >= 0 && !pw.fullscreen) {   /* a program's code, or a preemptible section of its system call */
        mw_preempts++;
        if (!user) mw_kpreempts++;
        int section = mw_kpreempt_ok; mw_kpreempt_ok = 0;                                  /* the flag is this program's: not on while others run */
        pw_yield();                                /* back to the desktop; the program continues from here, on its own stack, when it is next resumed */
        mw_kpreempt_ok = section;
    }
}

void timer_irq_init(void) {
#ifdef MW_X86_64
    idt_set64(0x20, mw_isr_timer, 0x8E, 0); idt_set64(0x27, mw_isr_spurious, 0x8E, 0); idt_set64(0x2F, mw_isr_spurious, 0x8E, 0); idt_set64(0xFF, mw_isr_spurious, 0x8E, 0);
#else
    u32 cs;
    __asm__ volatile ("movl %%cs, %0" : "=r"(cs));
    u32 a = (u32)(unsigned long)mw_isr_timer, s = (u32)(unsigned long)mw_isr_spurious;
    idt_gates[0x20].lo = (a & 0xFFFFu) | ((cs & 0xFFFFu) << 16); idt_gates[0x20].hi = (a & 0xFFFF0000u) | 0x8E00u;
    idt_gates[0x27].lo = (s & 0xFFFFu) | ((cs & 0xFFFFu) << 16); idt_gates[0x27].hi = (s & 0xFFFF0000u) | 0x8E00u;
    idt_gates[0x2F].lo = idt_gates[0x27].lo; idt_gates[0x2F].hi = idt_gates[0x27].hi;
#endif
    u32 fl = irq_save();
    outb(0x20, 0x11); outb(0xA0, 0x11);            /* the two 8259s: ICW1 (init, ICW4 follows) ... */
    outb(0x21, 0x20); outb(0xA1, 0x28);            /* ... ICW2: IRQ0-7 -> vectors 0x20-0x27, IRQ8-15 -> 0x28-0x2F (the BIOS left them on top of the CPU exceptions) */
    outb(0x21, 0x04); outb(0xA1, 0x02);            /* ... ICW3: the slave sits on IRQ2 */
    outb(0x21, 0x01); outb(0xA1, 0x01);            /* ... ICW4: 8086 mode */
    outb(0x21, 0xFE); outb(0xA1, 0xFF);            /* every line masked except IRQ0: the keyboard, mouse and disks are polled */
#ifdef MW_X86_64
    /* 1.1-alpha-15-y: the local APIC's timer is the tick when there is one and it counts; the 8259s are then masked completely. (The PIT is programmed below either way: it is the fallback, and
     * the time base falls back to it too.) */
    apic_ioapic_init();
    if (apic_init() && apic_timer_start(1000u)) { outb(0x21, 0xFF); apic_on = 1; }
#endif
    outb(0x43, 0x34);                              /* channel 0, lobyte/hibyte, mode 2 (rate generator) */
    outb(0x40, (u8)(MW_TIMER_RELOAD & 0xFFu)); outb(0x40, (u8)(MW_TIMER_RELOAD >> 8));
    pit_reload = MW_TIMER_RELOAD;
    mw_timer_on = 1;
    irq_restore(fl);
    __asm__ volatile ("sti" : : : "memory");
#ifdef MW_X86_64
    /* Verify, do not assume: 50 ms by the time base, and the tick must have come about that many times. If the APIC timer is silent, go back to the PIT. */
    u32 t0 = mw_irq_ticks; mw_delay_us(50000);
    u32 n = mw_irq_ticks - t0;
    serial_puts("[TIMER] tick check ("); serial_puts(apic_on ? "local APIC" : "PIT"); serial_puts("): "); serial_put_dec(n); serial_puts(" interrupts in 50 ms\n");
    if (apic_on && n < 25u) {
        serial_puts("[TIMER] the APIC timer is silent: back to the PIT\n");
        apic_timer_stop(); apic_on = 0; outb(0x21, 0xFE);
    }
    if (apic_on) apic_ioapic_selftest();
#endif
}
#endif
