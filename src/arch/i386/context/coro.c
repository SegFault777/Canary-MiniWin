/* SPDX-License-Identifier: GPL-3.0-only */
/* coro.c -- the definitions of arch/i386/context/coro.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "arch/i386/context/coro.h"
#include "kernel/types.h"

#if defined(MW_X86_64)
/* 1.1-alpha-15-w: System V x86-64 -- rbx, rbp, r12-r15 must survive; rdi = where to store the old stack pointer (a u32: every stack lives below 4 GB), esi = the new one. */
__asm__(
    ".text\n"
    ".globl mw_coro_switch\n"
    "mw_coro_switch:\n"
    "    push %rbp\n push %rbx\n push %r12\n push %r13\n push %r14\n push %r15\n"
    "    mov %esp, (%rdi)\n"
    "    mov %esi, %esp\n"                  /* (a 32-bit move into esp zero-extends: rsp = the new stack) */
    "    pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbx\n pop %rbp\n"
    "    ret\n"
);
u32 coro_prepare(void *stack_base, u32 stack_bytes, void (*entry)(void)) {
    u64 *top = (u64 *)(((unsigned long)stack_base + stack_bytes) & ~15ul);
    *--top = 0;                          /* the return address `entry` would have (never used) */
    *--top = (u64)(unsigned long)entry;  /* what the first switch's `ret` pops: entry then starts with rsp = 8 mod 16, as after a call */
    for (int i = 0; i < 6; i++) *--top = 0;
    return (u32)(unsigned long)top;
}
#else
__asm__(
    ".text\n"
    ".globl mw_coro_switch\n"
    "mw_coro_switch:\n"
    "    movl 4(%esp), %eax\n"          /* where to store the old stack pointer */
    "    movl 8(%esp), %edx\n"          /* the new stack pointer */
    "    pushl %ebp\n    pushl %ebx\n    pushl %esi\n    pushl %edi\n"
    "    movl %esp, (%eax)\n"
    "    movl %edx, %esp\n"
    "    popl %edi\n    popl %esi\n    popl %ebx\n    popl %ebp\n"
    "    ret\n"
);

/* The stack pointer value to hand to mw_coro_switch() as `to` for a fresh context that will start in `entry`. */
u32 coro_prepare(void *stack_base, u32 stack_bytes, void (*entry)(void)) {
    u32 *top = (u32 *)((u8 *)stack_base + stack_bytes);
    *--top = 0;                          /* a return address for `entry` itself (never used: it must not return) */
    *--top = (u32)(unsigned long)entry;  /* what the first switch's `ret` pops */
    *--top = 0; *--top = 0; *--top = 0; *--top = 0;     /* ebp ebx esi edi, popped in the opposite order they are pushed */
    return (u32)(unsigned long)top;
}
#endif
