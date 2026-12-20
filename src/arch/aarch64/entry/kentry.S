/* SPDX-License-Identifier: GPL-3.0-only */
/* kentry.S (AArch64) -- the kernel's first instructions (1.1-alpha-15-w). The UEFI loader (src/arch/aarch64/boot/handoff.c) copied the kernel to MW_KERNEL_BASE (0x40900000), switched the
 * MMU and the caches off and branched here with x0 = the boot information (include/kernel/bootinfo.h). We are at EL1 (or EL2), interrupts masked, running on physical addresses.
 * In order: a stack, .bss cleared (8 bytes at a time: with the MMU off every access is "device" memory and must be aligned), the MMU on (src/arch/aarch64/mm/mmu.c), the exception
 * vectors installed, then kmain(). The stack address is a hand-kept copy of MW_RAM_BASE + MW_STACK_TOP (src/arch/i386/mm/memmap.h). */
    .section .text.entry, "ax"
    .globl _start
_start:
    msr     daifset, #0xf
    mov     x19, x0
    ldr     x1, =0x40180000
    mov     sp, x1
    ldr     x2, =_bss_start
    ldr     x3, =_bss_end
1:  cmp     x2, x3
    b.hs    2f
    str     xzr, [x2], #8
    b       1b
2:  bl      a64_mmu_init
    bl      a64_vectors_install
    mov     x0, x19
    bl      a64_boot_note
    bl      kmain
3:  wfe
    b       3b

/* ---- the exception vector table: 16 entries of 128 bytes, 2 KB aligned. Only "current EL, SPx" (sync at +0x200, IRQ at +0x280) is used; the rest report themselves as faults. */
    .section .text.vectors, "ax"
    .balign 2048
    .globl a64_vector_table
a64_vector_table:
    .rept 4                                     /* current EL, SP0: not used */
    .balign 128
    b       a64_sync_entry
    .endr
    .balign 128                                 /* +0x200: current EL, SPx, synchronous */
    b       a64_sync_entry
    .balign 128                                 /* +0x280: current EL, SPx, IRQ */
    b       a64_irq_entry
    .balign 128                                 /* +0x300: FIQ */
    b       a64_sync_entry
    .balign 128                                 /* +0x380: SError */
    b       a64_sync_entry
    .rept 8                                     /* lower EL: not used */
    .balign 128
    b       a64_sync_entry
    .endr

    .balign 128
    .text
    .globl a64_sync_entry
a64_sync_entry:
    sub     sp, sp, #272
    stp     x0, x1, [sp, #0]
    stp     x2, x3, [sp, #16]
    stp     x4, x5, [sp, #32]
    stp     x6, x7, [sp, #48]
    stp     x8, x9, [sp, #64]
    stp     x10, x11, [sp, #80]
    stp     x12, x13, [sp, #96]
    stp     x14, x15, [sp, #112]
    stp     x16, x17, [sp, #128]
    stp     x18, x19, [sp, #144]
    stp     x20, x21, [sp, #160]
    stp     x22, x23, [sp, #176]
    stp     x24, x25, [sp, #192]
    stp     x26, x27, [sp, #208]
    stp     x28, x29, [sp, #224]
    str     x30, [sp, #240]
    mrs     x0, esr_el1
    mrs     x1, elr_el1
    mov     x2, sp
    bl      a64_fault
4:  wfe
    b       4b

/* IRQ: only the caller-saved registers need saving, the C handler keeps the rest. It may switch stacks (a coroutine yield) and come back, which is why nothing is kept in registers across it. */
    .globl a64_irq_entry
a64_irq_entry:
    sub     sp, sp, #192
    stp     x0, x1, [sp, #0]
    stp     x2, x3, [sp, #16]
    stp     x4, x5, [sp, #32]
    stp     x6, x7, [sp, #48]
    stp     x8, x9, [sp, #64]
    stp     x10, x11, [sp, #80]
    stp     x12, x13, [sp, #96]
    stp     x14, x15, [sp, #112]
    stp     x16, x17, [sp, #128]
    stp     x18, x29, [sp, #144]
    str     x30, [sp, #160]
    mrs     x0, elr_el1
    mrs     x1, spsr_el1
    stp     x0, x1, [sp, #168]
    bl      a64_irq_c
    ldp     x0, x1, [sp, #168]
    msr     elr_el1, x0
    msr     spsr_el1, x1
    ldp     x0, x1, [sp, #0]
    ldp     x2, x3, [sp, #16]
    ldp     x4, x5, [sp, #32]
    ldp     x6, x7, [sp, #48]
    ldp     x8, x9, [sp, #64]
    ldp     x10, x11, [sp, #80]
    ldp     x12, x13, [sp, #96]
    ldp     x14, x15, [sp, #112]
    ldp     x16, x17, [sp, #128]
    ldp     x18, x29, [sp, #144]
    ldr     x30, [sp, #160]
    add     sp, sp, #192
    eret
