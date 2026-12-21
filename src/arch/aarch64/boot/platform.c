/* SPDX-License-Identifier: GPL-3.0-only */
/* platform.c (AArch64) -- where the devices are, from what the firmware says (1.1-alpha-15-y).
 *
 * Until now the AArch64 kernel knew QEMU's `virt` machine by heart: the UART at 0x09000000, PCI configuration space at 0x3F000000, the interrupt controller at 0x08000000. A real machine has them
 * elsewhere. The ACPI tables say where (platform/acpi/tables.h): SPCR the serial console, MCFG the ECAM window and its buses, the MADT the GIC and its version, the GTDT the timer's interrupt, the FADT
 * whether PSCI calls go through HVC or SMC. a64_platform_init() copies those into the variables below, each checked (below 4 GB: the kernel's addresses are 32 bits wide; a kind of device this
 * kernel can drive); anything the firmware does not describe, or describes as something this kernel cannot use, keeps the QEMU `virt` value and the serial log says so. The defaults are not
 * silent assumptions any more: they are fallbacks that are reported. */
#ifdef MW_AARCH64
#include "arch/aarch64/boot/platform.h"
#include "platform/acpi/tables.h"
#include "drivers/serial/serial.h"

unsigned long a64_uart_base = 0x09000000ul;      /* PL011 */
unsigned long a64_ecam_base = 0x3F000000ul;
u32 a64_pci_buses = 16;
unsigned long a64_gicd = 0x08000000ul, a64_gicc = 0x08010000ul, a64_gicr = 0;
unsigned long a64_gicr_len = 0;
u32 a64_gic_version = 2;
u32 a64_timer_irq = 30;
int a64_psci_hvc = 1;

static void note(const char *what, const char *how) { serial_puts("[PLAT] "); serial_puts(what); serial_puts(": "); serial_puts(how); serial_puts("\n"); }

void a64_platform_init(void) {
    const acpi_info_t *a = acpi_info();
    if (!a->ok) { note("no ACPI", "QEMU virt defaults for the UART, PCI, GIC and timer"); return; }
    if (a->has_spcr && a->uart_type == 3 && a->uart_space == 0 && a->uart_base && a->uart_base < 0xFFFFF000ull) { a64_uart_base = (unsigned long)a->uart_base; }
    else note("serial", "SPCR missing or not a PL011 in memory space: the default PL011 address is kept");
    if (a->necam && a->ecam[0].segment == 0 && a->ecam[0].base && a->ecam[0].base < 0xFFFFF000ull) { a64_ecam_base = (unsigned long)a->ecam[0].base; a64_pci_buses = (u32)a->ecam[0].bus_last + 1u - a->ecam[0].bus_first; if (a->ecam[0].bus_first) note("PCI", "the ECAM window does not start at bus 0: only bus 0.. is scanned from its first bus"); }
    else note("PCI", "MCFG missing: the default ECAM window is kept");
    if (a->gicd_base && a->gicd_base < 0xFFFFF000ull && (a->gic_version == 2 || a->gic_version == 3)) {
        a64_gicd = (unsigned long)a->gicd_base; a64_gic_version = a->gic_version;
        if (a->gic_version == 2 && a->gicc_base && a->gicc_base < 0xFFFFF000ull) a64_gicc = (unsigned long)a->gicc_base;
        else if (a->gic_version == 3 && a->gicr_base && a->gicr_base < 0xFFFFF000ull) { a64_gicr = (unsigned long)a->gicr_base; a64_gicr_len = a->gicr_length; }
        else note("interrupts", "the MADT gives no usable CPU interface / redistributor: defaults kept");
    } else note("interrupts", "MADT has no GICv2/GICv3 distributor this kernel can use: the QEMU virt GICv2 is assumed");
    if (a->has_gtdt && a->timer_gsiv >= 16 && a->timer_gsiv < 32) a64_timer_irq = a->timer_gsiv;
    else note("timer", "GTDT missing or its interrupt is not a private one: interrupt 30");
    if (a->has_fadt && (a->arm_boot_arch & 1u)) a64_psci_hvc = (a->arm_boot_arch >> 1) & 1;
    else note("PSCI", "FADT does not say how to call it: HVC");
}
#endif
