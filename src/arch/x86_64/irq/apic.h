/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_X86_64_APIC_H
#define MW_X86_64_APIC_H
#include "kernel/types.h"

/* apic.h (x86-64) -- the local APIC and the I/O APIC (1.1-alpha-15-y).
 *
 * The 8259 pair and the 8254 timer are what the kernel has used for its tick since the first alpha; they work everywhere a PC emulator runs, and on most machines because the chipset keeps compatible ones
 * around. A machine built without them, or with them wired through the I/O APIC only, gives no tick at all -- and a kernel that only knows the old way hangs at the first wait. Every x86-64 CPU has a
 * local APIC with its own timer, so the 64-bit kernel starts that first, calibrated against the clock the ACPI tables provide (delay.h: mw_timebase_init), and keeps the PIT as the fallback it checks
 * for if the APIC timer does not tick. The 8259s are masked completely when the local APIC runs.
 *   * xAPIC (registers in memory at the base the MADT / IA32_APIC_BASE gives) and x2APIC (registers are MSRs; firmware on bigger machines leaves the CPU in that mode) are both handled.
 *   * The I/O APIC (MADT type 1) is reset with all its inputs masked. apic_route_isa() programs one input for an ISA interrupt, honouring the MADT's interrupt source overrides (the PIT is almost always
 *     rerouted from IRQ 0 to input 2); nothing in the kernel needs a device interrupt yet (keyboard, mouse, disks and USB are polled), so the first user is the boot-time self-check in apic.c. */
extern int apic_on;                       /* 1 while the local APIC timer is the kernel's tick */
int apic_init(void);                      /* enables the local APIC of this CPU; 0 = there is none (or it cannot be used) */
int apic_timer_start(u32 hz);             /* calibrates its timer against the time base and starts it, periodic, on vector 0x20; 0 = failed */
void apic_timer_stop(void);
void apic_eoi(void);
void apic_ioapic_init(void);              /* every input of every I/O APIC masked */
int apic_route_isa(u8 irq, u8 vector);    /* ISA interrupt `irq` -> `vector` on this CPU, edge/level and polarity as the MADT says; 0 = no I/O APIC input for it */
void apic_ioapic_selftest(void);          /* routes the PIT through the I/O APIC for 20 ms and reports how many interrupts came */
#endif
