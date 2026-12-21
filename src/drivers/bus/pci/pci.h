/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef PCI_H
#define PCI_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "drivers/serial/serial.h"

/* ============================================================
 * PCI configuration space -- the "phone book" every PCI device sits
 * behind. Two ports handle all of it: write a (bus, slot, function,
 * register) address to 0xCF8, then read or write the 32-bit value at
 * 0xCFC. This is the actual mechanism real BIOSes and real OSes use to
 * find hardware; there's no shortcut version.
 * ============================================================ */
#define PCI_CONFIG_ADDR 0xCF8
#define PCI_CONFIG_DATA 0xCFC

static inline u32 pci_make_address(u8 bus, u8 slot, u8 func, u8 offset) {
    return (u32)0x80000000
         | ((u32)bus << 16)
         | ((u32)slot << 11)
         | ((u32)func << 8)
         | ((u32)offset & 0xFC);
}

#ifdef MW_AARCH64
/* 1.1-alpha-15-w: no ports on AArch64: configuration space is memory (ECAM, one 4 KB page per function). QEMU's virt machine with highmem=off puts it at 0x3F000000, 256 buses. */
extern unsigned long a64_ecam_base;             /* (arch/aarch64/boot/platform.c: from the ACPI MCFG table when there is one) */
extern u32 a64_pci_buses;
static inline volatile u32 *pci_ecam(u8 bus, u8 slot, u8 func, u8 offset) {
    return (volatile u32 *)(a64_ecam_base + ((unsigned long)bus << 20) + ((unsigned long)slot << 15) + ((unsigned long)func << 12) + (offset & 0xFCu));
}
static inline u32 pci_config_read32(u8 bus, u8 slot, u8 func, u8 offset) { return *pci_ecam(bus, slot, func, offset); }
#else
static inline u32 pci_config_read32(u8 bus, u8 slot, u8 func, u8 offset) {
    outl(PCI_CONFIG_ADDR, pci_make_address(bus, slot, func, offset));
    return inl(PCI_CONFIG_DATA);
}
#endif

static inline u16 pci_config_read16(u8 bus, u8 slot, u8 func, u8 offset) {
    u32 v = pci_config_read32(bus, slot, func, offset & 0xFC);
    return (u16)(v >> ((offset & 2) * 8));
}

#ifdef MW_AARCH64
static inline void pci_config_write32(u8 bus, u8 slot, u8 func, u8 offset, u32 value) { *pci_ecam(bus, slot, func, offset) = value; }
#else
static inline void pci_config_write32(u8 bus, u8 slot, u8 func, u8 offset, u32 value) {
    outl(PCI_CONFIG_ADDR, pci_make_address(bus, slot, func, offset));
    outl(PCI_CONFIG_DATA, value);
}
#endif

typedef struct {
    u8 bus, slot, func;
    u16 vendor_id, device_id;
    u8 class_code, subclass, prog_if;
    u32 bar0, bar1;
} pci_device_t;

#define PCI_MAX_DEVICES 64
extern pci_device_t pci_devices[PCI_MAX_DEVICES];
extern int pci_device_count;

/* Network controllers we specifically know how to drive (or plan to).
 * Anything else just gets logged, not touched. */
#define PCI_CLASS_NETWORK 0x02

/* Walks every bus/slot/function looking for anything that answers
 * (vendor id != 0xFFFF means "something is here"). Logs every device it
 * finds over the serial port -- there's no VGA-console equivalent for
 * this kind of raw enumeration dump, and piping it to `-serial file:...`
 * is the standard way hobby OS devs have always debugged exactly this
 * step. Doesn't touch or initialize anything; that's the driver's job,
 * once we know what's actually out there. */
void pci_scan(void);

pci_device_t *pci_find_device(u16 vendor_id, u16 device_id);

/* Flips on bit 2 (Bus Master Enable) in the PCI command register, plus
 * I/O-space and memory-space access (bits 0-1) for good measure. Every
 * NIC that does DMA -- which is to say every NIC worth writing a driver
 * for -- needs this set before it's allowed to touch system memory on
 * its own. BIOSes usually leave PCI devices with this off by default. */
void pci_enable_bus_mastering(u8 bus, u8 slot, u8 func);

#endif
