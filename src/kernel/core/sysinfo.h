/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SYSINFO_H
#define SYSINFO_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "drivers/bus/pci/pci.h"
#include "arch/i386/cpu/delay.h"
#include "arch/i386/mm/memmap.h"

/* sysinfo.h -- what the machine is, for the Terminal's `fetch`: the CPU's name and speed, how busy the kernel is, the graphics
 * adapter and its video memory, the RAM. Everything here is read from the hardware's own answers (CPUID, the PCI list, the VESA
 * controller block the boot loader fetched, the BIOS memory figure, the TSC against the PIT) -- nothing is invented, and where
 * a machine will not say, the value is reported as unknown instead of guessed.
 *
 * "CPU usage" needs an honest definition, because this kernel never halts the processor (interrupts are not used, the main loop
 * paces itself by spinning in delay()), so the core is, physically, always 100% busy. What does vary is how much of each main-loop
 * pass goes on real work -- input, network, drawing -- versus the pacing spin. That share, averaged over the last ~32 passes using
 * the TSC, is what `fetch` shows as the CPU load; kmain() feeds it through sysinfo_account(). */

extern u32 sysinfo_boot_s;

static inline void sysinfo_cpuid(u32 leaf, u32 *a, u32 *b, u32 *c, u32 *d) {
    __asm__ volatile ("cpuid" : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d) : "0"(leaf), "2"(0));
}

extern int sysinfo_tsc_ok;
void sysinfo_probe(void);
static inline u32 sysinfo_tsc32(void) {                   /* the low 32 bits of the time-stamp counter (0 where there is none) */
    if (!sysinfo_tsc_ok) return 0;                        /* (RDTSC would fault on such a CPU) */
    u32 lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    (void)hi;
    return lo;
}

/* Writes the CPU's name into out[49]: the brand string where the CPU has one (CPUID 80000002h-4h), else the vendor string
 * (e.g. "GenuineIntel") with the family number, else "unknown". Leading blanks (Intel pads) are removed. */
void sysinfo_cpu_name(char *out);

/* The TSC frequency in MHz, measured against the PIT over 20 ms (costs those 20 ms). 0 = no TSC. Under a hypervisor this is the
 * speed the virtual CPU runs at, not the host's marketing number. */
u32 sysinfo_cpu_mhz(void);

/* ---- CPU load: share of each main-loop pass spent working (see the header comment) ---- */
extern u32 sysinfo_work;
extern u32 sysinfo_total;
static inline void sysinfo_account(u32 work_cycles, u32 idle_cycles) {
    if (work_cycles > 0x03FFFFFFu) work_cycles = 0x03FFFFFFu;     /* a stalled pass must not overflow the sums */
    if (idle_cycles > 0x03FFFFFFu) idle_cycles = 0x03FFFFFFu;
    sysinfo_work  = sysinfo_work  - (sysinfo_work  >> 5) + work_cycles;
    sysinfo_total = sysinfo_total - (sysinfo_total >> 5) + work_cycles + idle_cycles;
}
/* 0..100, or -1 if the machine has no TSC / nothing has been measured yet */
int sysinfo_cpu_load(void);

/* ---- graphics ---- */
/* The VESA controller block the boot loader read with INT 10h AX=4F00h (src/arch/i386/boot/stage2.asm keeps it at 0x6000). */
#define SYSINFO_VBE_INFO 0x6000u

/* Video memory in KB as the BIOS reports it (TotalMemory counts 64 KB blocks); 0 = unknown. */
u32 sysinfo_vram_kb(void);
/* A readable name for the display adapter: the well-known virtual adapters by PCI id, otherwise "<vendor> <device id>" for the
 * first PCI device of class 03 (display), else the VESA OEM string, else "unknown". Writes into out[40]. */
void sysinfo_gpu_name(char *out);

/* ---- memory ---- */
/* The RAM the BIOS reported in KB (src/arch/i386/boot/stage2.asm's INT 15h E801h probe leaves it at 0x9200); 0 = none. */
u32 sysinfo_ram_kb(void);
/* The RAM the kernel has set aside for itself in KB: everything below the end of the fixed regions (memmap.h). Reserved, not
 * necessarily touched -- there is no allocator to count real use. */
u32 sysinfo_ram_reserved_kb(void);

#endif
