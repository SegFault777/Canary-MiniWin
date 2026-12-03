/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ACPI_H
#define ACPI_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "drivers/serial/serial.h"

/* acpi.h -- exactly one thing from ACPI: turning the machine off (the "S5" soft-off sleep state). Before this a shutdown
 * painted "It's now safe to turn off your computer." and stopped the CPU -- honest, but in a virtual machine (or on any
 * ATX board) the power stays on and the person has to close the window / hold the button themselves.
 *
 * How S5 works, minimally: firmware leaves an RSDP in low memory -> it points at the RSDT -> the RSDT lists the tables, one
 * of which is the FADT ("FACP"). The FADT names the power-management control register (PM1a_CNT) and the DSDT. The value
 * that means "sleep type S5" is not in a register table but in the DSDT's AML bytecode, as `Name (_S5, Package () { a, b, ...})`;
 * the usual trick -- used by hobby kernels for decades -- is to find the bytes "_S5_" in the DSDT and read the package's
 * first two elements without an AML interpreter. Writing (SLP_TYP << 10) | SLP_EN (bit 13) to PM1a_CNT (and PM1b_CNT if
 * there is one) then powers off. If the firmware has not switched the chipset into ACPI mode, the FADT's SMI_CMD port plus
 * ACPI_ENABLE value does that first.
 *
 * Fallbacks, only when CPUID says we are under a hypervisor (writing a stray port on real hardware is not something to
 * do blind): the ports QEMU/Bochs (0x604, 0xB004) and VirtualBox (0x4004) wire to "power off".
 * Everything is bounds-checked: a corrupt table makes acpi_poweroff() return, never fault. */

static inline int acpi_sig(const u8 *t, const char *s) { return t[0] == (u8)s[0] && t[1] == (u8)s[1] && t[2] == (u8)s[2] && t[3] == (u8)s[3]; }
static inline u32 acpi_u32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static inline int acpi_table_ok(const u8 *t, const char *sig) {
    if (!acpi_sig(t, sig)) return 0;
    u32 len = acpi_u32(t + 4);
    if (len < 36 || len > 0x100000u) return 0;
    u8 sum = 0;
    for (u32 i = 0; i < len; i++) sum = (u8)(sum + t[i]);
    return sum == 0;
}

/* Tries to power the machine off. Returns only if every method failed. */
void acpi_poweroff(void);

#endif
