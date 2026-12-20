/* SPDX-License-Identifier: GPL-3.0-only */
/* fatal.c -- the definitions of arch/i386/irq/fatal.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "arch/i386/irq/fatal.h"
#include "drivers/console/vga.h"
#include "drivers/serial/serial.h"
#include "font_latin_data.h"
#include "gfx/font/font.h"
#include "kernel/rust.h"                  /* mw_rust_panic(): declared in the C <-> Rust boundary header, so the compiler checks this definition */
#include "kernel/types.h"

void fatal_hex(char *out, u32 v, int digits) {
    for (int i = 0; i < digits; i++) { u32 n = (v >> (4 * (digits - 1 - i))) & 15u; out[i] = (char)(n < 10 ? '0' + n : 'A' + n - 10); }
    out[digits] = 0;
}

/* appends s to the line being built in buf (capacity cap, including the NUL) */
void fatal_cat(char *buf, int cap, const char *s) {
    int n = 0; while (buf[n]) n++;
    while (*s && n < cap - 1) buf[n++] = *s++;
    buf[n] = 0;
}

/* Full-screen message: lines[0] is the headline. Never returns. */
void fatal_screen(const char *const *lines, int count) {
    for (int i = 0; i < count; i++) { serial_puts(i ? "        " : "[FATAL] "); serial_puts(lines[i]); serial_putc('\n'); }
    vga_init_display();                                           /* safe to repeat; picks the framebuffer the boot loader set up */
    if (vga_lfb_ptr) {
        u32 bg = 0x0000AAu;        /* classic blue screen (0x00RRGGBB: vga_putpixel() converts to the mode's depth) */
        u32 fg = 0xFFFFFFu;
        for (int y = 0; y < VGA_HEIGHT; y++) for (int x = 0; x < VGA_WIDTH; x++) vga_putpixel(x, y, bg);
        int y = 20;
        for (int i = 0; i < count && i < FATAL_MAX_LINES; i++, y += FONT_CELL + 4) {
            int x = 14;
            for (const char *c = lines[i]; *c; c++, x += FONT_CELL) {
                char ch = *c;
                if (ch < FONT_LATIN_FIRST_CP || ch >= FONT_LATIN_FIRST_CP + FONT_LATIN_COUNT) continue;
                const u16 *g = font_latin[(int)(unsigned char)ch - FONT_LATIN_FIRST_CP];
                for (int row = 0; row < FONT_LATIN_ROWS; row++)                      /* (the cell and the descender rows under it) */
                    for (int col = 0; col < FONT_CELL; col++)
                        if (g[row] & (0x8000 >> col)) vga_putpixel(x + col, y + row, fg);
            }
        }
    }
#ifdef MW_AARCH64
    for (;;) { __asm__ volatile ("msr daifset, #0xf\n wfe"); }
#else
    for (;;) { __asm__ volatile ("cli; hlt"); }
#endif
}

/* A Rust panic (src/kernel/debug/panic.rs) is a kernel bug: stop with a named error screen. `file` is not NUL-terminated. */
__attribute__((used)) void mw_rust_panic(const char *file, u32 len, u32 line) {
    char l[FATAL_MAX_LINES][64];
    const char *p[FATAL_MAX_LINES];
    for (int i = 0; i < FATAL_MAX_LINES; i++) { l[i][0] = 0; p[i] = l[i]; }
    fatal_cat(l[0], 64, "MiniWin has stopped.");
    fatal_cat(l[2], 64, "ERROR MW-K11 RUST_PANIC");
    fatal_cat(l[3], 64, "file ");
    { int n = 0; while (l[3][n]) n++; for (u32 i = 0; i < len && n < 62; i++) l[3][n++] = file[i]; l[3][n] = 0; }
    char h[9];
    fatal_cat(l[4], 64, "line "); fatal_hex(h, line, 4); fatal_cat(l[4], 64, h);
    fatal_cat(l[6], 64, "The Rust half of the kernel hit a bug. Restart the");
    fatal_cat(l[7], 64, "machine and report the file and line above.");
    fatal_screen(p, 8);
    for (;;) { }
}

/* ---- CPU exceptions ---- */
static const char *const cpu_exc_names[20] = {
    "DIVIDE_ERROR", "DEBUG", "NMI", "BREAKPOINT", "OVERFLOW", "BOUND_RANGE", "INVALID_OPCODE", "DEVICE_NOT_AVAILABLE",
    "DOUBLE_FAULT", "COPROCESSOR_OVERRUN", "INVALID_TSS", "SEGMENT_NOT_PRESENT", "STACK_FAULT", "GENERAL_PROTECTION",
    "PAGE_FAULT", "RESERVED", "X87_FP_ERROR", "ALIGNMENT_CHECK", "MACHINE_CHECK", "SIMD_FP_ERROR",
};

/* The assembly stubs in kentry.asm push the vector and an error code (0 where the CPU gives none), save the registers, and
 * call this with a pointer to the saved frame: edi esi ebp esp ebx edx ecx eax, vector, error, eip, cs, eflags. */
/* Set by apps/progwin.h: called first for every exception. If a program running in a window caused it, the hook stops THAT program and
 * switches back to the desktop -- it never returns in that case. It returns 0 when the fault was the kernel's own. */
int (*cpu_fault_hook)(const u32 *frame) = 0;

__attribute__((noreturn, used)) void cpu_fault(const u32 *f) {   /* not static: kentry.asm calls it */
    if (cpu_fault_hook) cpu_fault_hook(f);
    u32 cr2 = cpu_read_cr2();
    char l[FATAL_MAX_LINES][64];
    const char *p[FATAL_MAX_LINES];
    u32 vec = f[8];
    for (int i = 0; i < FATAL_MAX_LINES; i++) { l[i][0] = 0; p[i] = l[i]; }
    fatal_cat(l[0], 64, "MiniWin has stopped.");
    fatal_cat(l[2], 64, "ERROR MW-K10 CPU_EXCEPTION_");
    fatal_cat(l[2], 64, vec < 20 ? cpu_exc_names[vec] : "OTHER");
    char h[9];
    fatal_cat(l[3], 64, "vector "); fatal_hex(h, vec, 2); fatal_cat(l[3], 64, h);
    fatal_cat(l[3], 64, "  error code "); fatal_hex(h, f[9], 8); fatal_cat(l[3], 64, h);
    fatal_cat(l[4], 64, "EIP "); fatal_hex(h, f[10], 8); fatal_cat(l[4], 64, h);
    fatal_cat(l[4], 64, "  CS "); fatal_hex(h, f[11], 4); fatal_cat(l[4], 64, h);
    fatal_cat(l[4], 64, "  EFLAGS "); fatal_hex(h, f[12], 8); fatal_cat(l[4], 64, h);
    static const char *const rn[7] = { "EAX ", "EBX ", "ECX ", "EDX ", "ESI ", "EDI ", "EBP " };
    static const int ri[7] = { 7, 4, 6, 5, 1, 0, 2 };
    for (int i = 0; i < 7; i++) {
        char *dst = l[5 + (i >> 1)];
        fatal_cat(dst, 64, rn[i]); fatal_hex(h, f[ri[i]], 8); fatal_cat(dst, 64, h); fatal_cat(dst, 64, "  ");
    }
    if (vec == 14) { fatal_cat(l[8], 64, "ADDRESS ACCESSED (CR2) "); fatal_hex(h, cr2, 8); fatal_cat(l[8], 64, h); }
    if (vec == 8) fatal_cat(l[8], 64, "Double fault: a stack overflow is the usual cause");
    fatal_cat(l[10], 64, "The kernel hit an unexpected CPU exception. Restart");
    fatal_cat(l[11], 64, "the machine. If it happens again, report the error");
    fatal_cat(l[12], 64, "name and EIP above (docs/en/dev/BOOT-PROCESS.md).");
    fatal_screen(p, 13);
    for (;;) { }
}

/* ---- the interrupt descriptor table: 32 exception gates ---- */
#ifdef MW_AARCH64
#elif defined(MW_X86_64)
extern u64 isr_stub_table[32];
#else
extern u32 isr_stub_table[32];
#endif

#ifndef MW_AARCH64
idt_gate_t idt_gates[0x81];       /* vectors 0-31: CPU exceptions; 0x80: the system call gate of ring-3 programs (ring3.h); the rest are not present */

#endif
#ifdef MW_AARCH64
void idt_init(void) { }                    /* the vectors are installed by kentry.S (a64_vectors_install) */
#elif defined(MW_X86_64)
void idt_set64(int vec, void (*handler)(void), u8 type, u8 ist) {
    u64 a = (u64)(unsigned long)handler;
    idt_gates[vec].off_lo = (u16)a; idt_gates[vec].sel = 0x08; idt_gates[vec].ist = ist; idt_gates[vec].type = type;
    idt_gates[vec].off_mid = (u16)(a >> 16); idt_gates[vec].off_hi = (u32)(a >> 32); idt_gates[vec].zero = 0;
}
void idt_init(void) {
    for (int i = 0; i < 32; i++) idt_set64(i, (void (*)(void))(unsigned long)isr_stub_table[i], 0x8E, i == 8 ? 1 : 0);      /* present, ring 0, interrupt gate; the double fault on IST1 (paging.c) */
    struct { u16 limit; u64 base; } __attribute__((packed)) d = { (u16)(sizeof idt_gates - 1), (u64)(unsigned long)idt_gates };
    __asm__ volatile ("lidt %0" : : "m"(d));
}
#else
void idt_init(void) {
    u32 cs;
    __asm__ volatile ("movl %%cs, %0" : "=r"(cs));
    for (int i = 0; i < 32; i++) {
        u32 a = isr_stub_table[i];
        idt_gates[i].lo = (a & 0xFFFFu) | ((cs & 0xFFFFu) << 16);
        idt_gates[i].hi = (a & 0xFFFF0000u) | 0x8E00u;           /* present, ring 0, 32-bit interrupt gate */
    }
    struct { u16 limit; u32 base; } __attribute__((packed)) d = { (u16)(sizeof idt_gates - 1), (u32)idt_gates };
    __asm__ volatile ("lidt %0" : : "m"(d));
}
#endif

