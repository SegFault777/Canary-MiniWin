/* SPDX-License-Identifier: GPL-3.0-only */
/* apic.c (x86-64) -- the definitions of apic.h. */
#ifdef MW_X86_64
#include "arch/x86_64/irq/apic.h"
#include "arch/i386/cpu/delay.h"
#include "arch/i386/cpu/io.h"
#include "arch/i386/irq/fatal.h"
#include "drivers/serial/serial.h"
#include "kernel/cpu.h"
#include "platform/acpi/tables.h"

int apic_on = 0;
static int lapic_ready, x2;
static unsigned long lapic_base;
static u32 lapic_cal_hz;                  /* the timer's input clock after the divider: counts per second */

#define MSR_APIC_BASE 0x1Bu
static inline u64 rdmsr(u32 m) { u32 lo, hi; __asm__ volatile ("rdmsr" : "=a"(lo), "=d"(hi) : "c"(m)); return ((u64)hi << 32) | lo; }
static inline void wrmsr(u32 m, u64 v) { __asm__ volatile ("wrmsr" : : "c"(m), "a"((u32)v), "d"((u32)(v >> 32))); }

/* Local APIC registers (offsets of the xAPIC page; the x2APIC MSR is 0x800 + offset / 16). */
enum { L_ID = 0x20, L_EOI = 0xB0, L_SVR = 0xF0, L_LVT_TIMER = 0x320, L_LVT_LINT0 = 0x350, L_LVT_LINT1 = 0x360, L_LVT_ERR = 0x370, L_TIMER_INIT = 0x380, L_TIMER_CUR = 0x390, L_TIMER_DIV = 0x3E0 };
static u32 lrd(u32 off) { return x2 ? (u32)rdmsr(0x800u + (off >> 4)) : *(volatile u32 *)(lapic_base + off); }
static void lwr(u32 off, u32 v) { if (x2) wrmsr(0x800u + (off >> 4), v); else *(volatile u32 *)(lapic_base + off) = v; }

int apic_init(void) {
    u32 a, b, c, d;
    mw_cpuid(1, 0, &a, &b, &c, &d);
    if (!(d & (1u << 9))) { serial_puts("[APIC] the CPU has no local APIC\n"); return 0; }
    u64 base = rdmsr(MSR_APIC_BASE);
    if (!(base & (1ull << 11))) { base |= 1ull << 11; wrmsr(MSR_APIC_BASE, base); base = rdmsr(MSR_APIC_BASE); }    // globally enabled (the firmware may have turned it off)
    if (!(base & (1ull << 11))) { serial_puts("[APIC] the local APIC cannot be enabled\n"); return 0; }
    x2 = (base >> 10) & 1;                                                         // firmware left it in x2APIC mode: the registers are MSRs now
    const acpi_info_t *ai = acpi_info();
    u64 addr = (ai->has_madt && ai->lapic_addr) ? ai->lapic_addr : (base & 0xFFFFFFFFFF000ull);
    if (!x2 && addr >= 0xFFFFF000ull) { serial_puts("[APIC] the local APIC lies above 4 GB: unusable\n"); return 0; }
    lapic_base = (unsigned long)addr;
    lwr(L_SVR, 0x100u | 0xFFu);                                                    // software enable, spurious vector 0xFF
    lwr(L_LVT_LINT0, 0x10000u);                                                    // the 8259 is not routed through here
    lwr(L_LVT_ERR, 0x10000u);
    lapic_ready = 1;
    serial_puts("[APIC] local APIC id "); serial_put_dec(lrd(L_ID) >> (x2 ? 0 : 24)); serial_puts(x2 ? " (x2APIC)" : " (xAPIC at 0x"); if (!x2) { serial_put_hex32((u32)lapic_base); serial_puts(")"); } serial_puts("\n");
    return 1;
}

void apic_eoi(void) { lwr(L_EOI, 0); }

int apic_timer_start(u32 hz) {
    if (!lapic_ready || !mw_timebase_ready()) { if (lapic_ready) serial_puts("[APIC] no time base to calibrate the timer against\n"); return 0; }
    lwr(L_TIMER_DIV, 0x3);                                                         // divide by 16
    lwr(L_LVT_TIMER, 0x10000u | 0x20u);                                            // masked, one-shot, vector 0x20
    lwr(L_TIMER_INIT, 0xFFFFFFFFu);
    mw_delay_us(10000);                                                            // 10 ms by the ACPI clock
    u32 used = 0xFFFFFFFFu - lrd(L_TIMER_CUR);
    lwr(L_TIMER_INIT, 0);
    if (used < 1000u || used > 0x7FFFFFFFu / 100u) { serial_puts("[APIC] the timer did not count plausibly in 10 ms\n"); return 0; }
    lapic_cal_hz = used * 100u;
    u32 per_tick = lapic_cal_hz / hz;
    lwr(L_LVT_TIMER, (1u << 17) | 0x20u);                                          // periodic, vector 0x20, not masked
    lwr(L_TIMER_INIT, per_tick);
    serial_puts("[APIC] timer: "); serial_put_dec(lapic_cal_hz / 1000u); serial_puts(" kHz after the divider, "); serial_put_dec(per_tick); serial_puts(" counts per tick\n");
    return 1;
}
void apic_timer_stop(void) { if (lapic_ready) { lwr(L_LVT_TIMER, 0x10000u | 0x20u); lwr(L_TIMER_INIT, 0); } }

/* ---- I/O APIC: index register at +0, data window at +0x10; redirection entry n is registers 0x10 + 2n (low) and 0x11 + 2n (high) ---- */
static u32 io_rd(unsigned long b, u32 r) { *(volatile u32 *)b = r; return *(volatile u32 *)(b + 0x10); }
static void io_wr(unsigned long b, u32 r, u32 v) { *(volatile u32 *)b = r; *(volatile u32 *)(b + 0x10) = v; }
static u32 io_entries(unsigned long b) { return ((io_rd(b, 1) >> 16) & 0xFFu) + 1u; }

void apic_ioapic_init(void) {
    const acpi_info_t *ai = acpi_info();
    for (u32 i = 0; i < ai->nioapic; i++) {
        unsigned long b = ai->ioapic[i].addr;
        if (!b || b >= 0xFFFFF000ul) continue;
        u32 n = io_entries(b);
        if (n > 240) continue;                                                     // not an I/O APIC: the version register reads nonsense
        for (u32 k = 0; k < n; k++) io_wr(b, 0x10 + 2 * k, 0x10000u);              // masked
        serial_puts("[APIC] I/O APIC "); serial_put_dec(ai->ioapic[i].id); serial_puts(": "); serial_put_dec(n); serial_puts(" inputs from interrupt "); serial_put_dec(ai->ioapic[i].gsi_base); serial_puts(", all masked\n");
    }
}

int apic_route_isa(u8 irq, u8 vector) {
    const acpi_info_t *ai = acpi_info();
    u32 gsi = irq, flags = 0;                                                       // ISA default: edge-triggered, active high, input = the IRQ number
    for (u32 i = 0; i < ai->niso; i++) if (ai->iso[i].bus == 0 && ai->iso[i].source == irq) { gsi = ai->iso[i].gsi; flags = ai->iso[i].flags; break; }
    u32 pol = flags & 3u, trg = (flags >> 2) & 3u;                                  // 0 = bus default (ISA: high, edge), 1 = high / edge, 3 = low / level
    for (u32 i = 0; i < ai->nioapic; i++) {
        unsigned long b = ai->ioapic[i].addr;
        u32 first = ai->ioapic[i].gsi_base;
        if (!b || b >= 0xFFFFF000ul || gsi < first || gsi >= first + io_entries(b)) continue;
        u32 idx = gsi - first;
        u32 lo = vector | ((pol == 3u) ? (1u << 13) : 0u) | ((trg == 3u) ? (1u << 15) : 0u);
        io_wr(b, 0x11 + 2 * idx, (lrd(L_ID) >> (x2 ? 0 : 24)) << 24);               // destination: this CPU (physical mode)
        io_wr(b, 0x10 + 2 * idx, lo);                                               // fixed delivery, unmasked
        return 1;
    }
    return 0;
}

/* The self-check: the PIT is still running (1 kHz); send its interrupt through the I/O APIC to vector 0x21 for 20 ms and count. If it arrives, the whole path -- the MADT's override, the I/O
 * APIC's redirection entry, the local APIC's acceptance -- works on this machine. */
static volatile u32 ioapic_test_count;
__attribute__((used)) void mw_ioapic_test_c(void) { ioapic_test_count++; apic_eoi(); }
__asm__ (
    ".text\n"
    ".globl mw_isr_ioapic_test\n"
    "mw_isr_ioapic_test:\n"
    "    push %rax\n push %rcx\n push %rdx\n push %rsi\n push %rdi\n push %r8\n push %r9\n push %r10\n push %r11\n"
    "    cld\n"
    "    call mw_ioapic_test_c\n"
    "    pop %r11\n pop %r10\n pop %r9\n pop %r8\n pop %rdi\n pop %rsi\n pop %rdx\n pop %rcx\n pop %rax\n"
    "    iretq\n"
);
extern char mw_isr_ioapic_test[];

void apic_ioapic_selftest(void) {
    const acpi_info_t *ai = acpi_info();
    if (!lapic_ready || !ai->nioapic) return;
    idt_set64(0x21, (void (*)(void))(unsigned long)mw_isr_ioapic_test, 0x8E, 0);
    ioapic_test_count = 0;
    if (!apic_route_isa(0, 0x21)) { serial_puts("[APIC] no I/O APIC input for the PIT: self-check skipped\n"); return; }
    mw_delay_us(20000);
    u32 n = ioapic_test_count;
    apic_ioapic_init();                                                             // masked again
    serial_puts("[APIC] I/O APIC self-check: "); serial_put_dec(n); serial_puts(n ? " PIT interrupts through it in 20 ms\n" : " interrupts in 20 ms (the routing does not work here)\n");
}
#endif
