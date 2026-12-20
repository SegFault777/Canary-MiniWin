/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef IO_H
#define IO_H
/* The absolute bedrock of this whole operation: talking to hardware
 * ports directly, because we don't have an OS underneath us to do it for
 * us. Everything else in this kernel is built on these few lines. No
 * pressure. */

typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;
typedef int             i32;
typedef unsigned long long u64;      /* (the same as kernel/types.h: C11 allows the repeat) */

#ifdef MW_AARCH64
/* 1.1-alpha-15-w: AArch64 has no I/O ports. Every port access is a no-op that reads back all ones ("nothing there"), which is what the drivers for PC-only hardware (the PS/2
 * controller, the IDE channels, the floppy controller, the PIC, CMOS) treat as an absent device; the hardware this kernel does talk to on AArch64 is memory-mapped. */
static inline u32 irq_save(void) { u64 f; __asm__ volatile ("mrs %0, daif\n msr daifset, #2" : "=r"(f) : : "memory"); return (u32)f; }
static inline void irq_restore(u32 f) { if (!(f & 0x80u)) __asm__ volatile ("msr daifclr, #2" : : : "memory"); }       /* DAIF.I is bit 7: set = masked */
static inline void outb(u16 port, u8 val) { (void)port; (void)val; }
static inline u8 inb(u16 port) { (void)port; return 0xFF; }
static inline void outw(u16 port, u16 val) { (void)port; (void)val; }
static inline u16 inw(u16 port) { (void)port; return 0xFFFF; }
static inline void outl(u16 port, u32 val) { (void)port; (void)val; }
static inline u32 inl(u16 port) { (void)port; return 0xFFFFFFFFu; }
static inline void io_wait(void) { }
#else
/* Interrupts: irq_save() turns them off and returns the old EFLAGS; irq_restore() turns them back on if they were on (1.1-alpha-15, arch/i386/irq/timer.h). */
#ifdef MW_X86_64
static inline u32 irq_save(void) { unsigned long f; __asm__ volatile ("pushfq; popq %0; cli" : "=r"(f) : : "memory"); return (u32)f; }
#else
static inline u32 irq_save(void) { u32 f; __asm__ volatile ("pushfl; popl %0; cli" : "=r"(f) : : "memory"); return f; }
#endif
static inline void irq_restore(u32 f) { if (f & 0x200u) __asm__ volatile ("sti" : : : "memory"); }

static inline void outb(u16 port, u8 val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline u8 inb(u16 port) {
    u8 ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void outw(u16 port, u16 val) {
    __asm__ volatile ("outw %0, %1" : : "a"(val), "Nd"(port));
}

static inline u16 inw(u16 port) {
    u16 ret;
    __asm__ volatile ("inw %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

/* 32-bit port I/O -- PCI configuration space access (0xCF8/0xCFC) needs
 * these; nothing before this point in the kernel did. */
static inline void outl(u16 port, u32 val) {
    __asm__ volatile ("outl %0, %1" : : "a"(val), "Nd"(port));
}

static inline u32 inl(u16 port) {
    u32 ret;
    __asm__ volatile ("inl %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void io_wait(void) {
    /* Classic trick: write garbage to an unused port (0x80, usually POST
     * codes) just to burn a few cycles so slow old hardware can catch its
     * breath. Nobody actually reads what we write here. It's a nap, not
     * a message. */
    outb(0x80, 0);
}

#endif
#endif
