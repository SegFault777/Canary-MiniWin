/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_AARCH64_PLATFORM_H
#define MW_AARCH64_PLATFORM_H
#include "kernel/types.h"
/* platform.h (AArch64) -- the device addresses the kernel uses, found from ACPI by a64_platform_init() (platform.c); QEMU virt's values until then, or when the firmware does not say. */
extern unsigned long a64_uart_base, a64_ecam_base, a64_gicd, a64_gicc, a64_gicr, a64_gicr_len;
extern u32 a64_pci_buses, a64_gic_version, a64_timer_irq;
extern int a64_psci_hvc;
void a64_platform_init(void);
#endif
