/* SPDX-License-Identifier: GPL-3.0-only */
/* coro.c -- the definitions of arch/i386/context/coro.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "arch/i386/context/coro.h"
#include "kernel/types.h"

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

