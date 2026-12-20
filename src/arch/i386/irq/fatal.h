/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef FATAL_H
#define FATAL_H
#include "kernel/types.h"

/* fatal.h -- when the kernel cannot continue, say WHY on the screen, by name.
 *
 * Two things live here. fatal_screen() paints a plain full-screen message straight into the video memory (no backbuffer, no
 * windows, nothing that could itself be what broke) and stops. And the CPU exception handlers: before 1.1-alpha-6 the kernel had
 * no interrupt descriptor table at all, so ANY fault -- a bad pointer, an instruction a virtual CPU does not implement --
 * triple-faulted, and a virtual machine just reset or showed a black screen. Now vectors 0-31 land in cpu_fault() and the person
 * sees "MW-K10 CPU_EXCEPTION_..." with the instruction address, which is what makes a crash in someone else's VMware or
 * VirtualBox reportable. Error names and codes: docs/en/dev/BOOT-PROCESS.md ("Error codes").
 *
 * Everything is also sent to the serial port, which still works when the screen does not. The screen is 640x480 at 11 pixels per
 * character: at most 58 characters per line, so every line below is kept shorter than that. */

#define FATAL_MAX_LINES 16

void fatal_hex(char *out, u32 v, int digits);

/* appends s to the line being built in buf (capacity cap, including the NUL) */
void fatal_cat(char *buf, int cap, const char *s);

/* Full-screen message: lines[0] is the headline. Never returns. */
void fatal_screen(const char *const *lines, int count);

/* The assembly stubs in kentry.asm push the vector and an error code (0 where the CPU gives none), save the registers, and
 * call this with a pointer to the saved frame: edi esi ebp esp ebx edx ecx eax, vector, error, eip, cs, eflags. */
/* Set by apps/progwin.h: called first for every exception. If a program running in a window caused it, the hook stops THAT program and
 * switches back to the desktop -- it never returns in that case. It returns 0 when the fault was the kernel's own. */
extern int (*cpu_fault_hook)(const u32 *frame);

__attribute__((noreturn, used)) void cpu_fault(const u32 *f);

#ifdef MW_AARCH64
typedef struct { u32 unused; } idt_gate_t;                                    /* (no IDT: the exception vector table is in kentry.S) */
static inline u32 cpu_read_cr2(void) { u64 v; __asm__ volatile ("mrs %0, far_el1" : "=r"(v)); return (u32)v; }       /* the faulting address (FAR_EL1) plays the part of CR2 */
#elif defined(MW_X86_64)
typedef struct { u16 off_lo, sel; u8 ist, type; u16 off_mid; u32 off_hi, zero; } __attribute__((packed)) idt_gate_t;     /* 1.1-alpha-15-w: a long-mode gate is 16 bytes */
void idt_set64(int vec, void (*handler)(void), u8 type, u8 ist);
static inline u32 cpu_read_cr2(void) { unsigned long v; __asm__ volatile ("mov %%cr2, %0" : "=r"(v)); return (u32)v; }
#else
typedef struct { u32 lo, hi; } idt_gate_t;
static inline u32 cpu_read_cr2(void) { u32 v; __asm__ volatile ("movl %%cr2, %0" : "=r"(v)); return v; }
#endif
#ifndef MW_AARCH64
extern idt_gate_t idt_gates[0x81];
#endif

void idt_init(void);

#endif
