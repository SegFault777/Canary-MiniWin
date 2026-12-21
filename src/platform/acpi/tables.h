/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_ACPI_TABLES_H
#define MW_ACPI_TABLES_H
#include "kernel/types.h"

/* tables.h -- reading the ACPI tables the firmware hands over (1.1-alpha-15-y).
 *
 * WHY. A PC emulator and a real machine differ most in what is described and what is merely assumed: where the interrupt controllers are, where PCI configuration space is, which clock to read, whether the
 * machine has a keyboard controller at all. The firmware says so in ACPI tables; the kernel used to assume (the old acpi.c scanned low memory for one thing, the shutdown). This module is the one place that
 * finds the RSDP, walks the RSDT/XSDT, validates every table it will look at, and pulls the few facts the rest of the kernel needs into one structure, acpi_info_t. It is NOT an AML interpreter: nothing in
 * the DSDT is executed (the shutdown's _S5 package is still found by pattern, in platform/pc/acpi/acpi.c). A machine without a usable table gets zeros in the structure and each consumer keeps its default.
 *
 * HOW STRICT. Every pointer is checked before it is followed: an address that is not below 4 GB (the kernel's identity map ends there), a length outside 36 bytes .. 1 MB, a checksum that does not add up to zero,
 * a table that overruns its own length, a signature that is not four upper-case letters or digits -- the table is skipped, with a line on the serial port saying which and why. A table that is skipped is not an error:
 * firmware ships broken tables, and the kernel must still start. The root table is never trusted for its own size: at most ACPI_MAX_TABLES entries are read.
 *
 * WHERE THE RSDP COMES FROM. UEFI: the loader copies the configuration table's pointer into the boot information (include/kernel/bootinfo.h). BIOS: the RSDP is somewhere in the first KB of the EBDA or in
 * 0xE0000..0xFFFFF on a 16-byte boundary (x86 only; acpi_tables_init(0) scans there). The checksum is checked (20 bytes, and the 36 of revision 2 and later). */
#define ACPI_MAX_TABLES 48
#define ACPI_MAX_IOAPIC 8
#define ACPI_MAX_ISO    16
#define ACPI_MAX_ECAM   4

typedef struct {
    char sig[4]; u32 length; u8 revision, checksum; char oem_id[6]; char oem_table_id[8]; u32 oem_revision, creator_id, creator_revision;
} __attribute__((packed)) acpi_hdr_t;

typedef struct { u32 id, addr, gsi_base; } acpi_ioapic_t;
typedef struct { u8 bus, source; u32 gsi; u16 flags; } acpi_iso_t;       /* an interrupt source override: ISA IRQ `source` is wired to global interrupt `gsi` (flags: polarity, trigger) */
typedef struct { u64 base; u16 segment; u8 bus_first, bus_last; } acpi_ecam_t;

typedef struct {
    int ok;                                  /* 1 once the root table was found and checked */
    u64 rsdp; u8 rsdp_revision; int xsdt;    /* the RSDP's address, its revision, whether the 64-bit XSDT is the root */
    u32 ntables;                             /* tables that passed the checks */
    char oem[7];

    /* MADT: interrupt controllers */
    int has_madt; u64 lapic_addr; int pcat_compat; u32 ncpus;       /* local APIC base, "also has 8259s", enabled processors */
    acpi_ioapic_t ioapic[ACPI_MAX_IOAPIC]; u32 nioapic;
    acpi_iso_t iso[ACPI_MAX_ISO]; u32 niso;
    u64 gicd_base; u8 gic_version; u64 gicc_base; u64 gicr_base; u32 gicr_length;  /* ARM: the GIC distributor, its version (2 or 3), the v2 CPU interface, the v3 redistributors */

    /* MCFG: PCI Express configuration space (ECAM) */
    acpi_ecam_t ecam[ACPI_MAX_ECAM]; u32 necam;

    /* SPCR: the serial console the firmware used */
    int has_spcr; u8 uart_type; u8 uart_space; u8 uart_width; u64 uart_base;   /* type 0 = 16550, 3 = PL011; space 0 = memory, 1 = I/O */

    /* GTDT: the ARM generic timer */
    int has_gtdt; u32 timer_gsiv; u32 timer_flags;                    /* the non-secure EL1 physical timer's interrupt (a PPI, 30 on QEMU virt) */

    /* FADT: power management and what the platform has */
    int has_fadt; u8 fadt_rev; u32 fadt_flags; u16 sci_int; u32 pm_tmr_port; int pm_tmr_32; u32 pm1a_cnt, pm1b_cnt, smi_cmd; u8 acpi_enable;
    u64 reset_addr; u8 reset_space, reset_value; int hw_reduced;
    u16 iapc_boot_arch;                      /* x86: bit 0 legacy devices, bit 1 8042 present, bit 2 VGA absent, bit 5 CMOS RTC absent */
    u16 arm_boot_arch;                       /* ARM: bit 0 PSCI, bit 1 PSCI through HVC (else SMC) */
    u64 dsdt;

    /* HPET */
    int has_hpet; u64 hpet_base; u16 hpet_min_tick;
} acpi_info_t;

/* Finds and validates the tables. rsdp_phys = the address the loader gave, or 0 to scan the BIOS areas (x86). Safe to call twice; returns 1 if a root table was found. */
int acpi_tables_init(u64 rsdp_phys);
const acpi_info_t *acpi_info(void);
/* The nth (from 0) valid table with this signature, or 0. */
const acpi_hdr_t *acpi_table(const char *sig, u32 nth);
/* x86 only: scan the BIOS areas for an RSDP (0 if none). */
u64 acpi_find_rsdp_bios(void);
/* The pure part, for the host test: does this buffer hold a table that passes every check (signature, length within `avail`, checksum)? */
int acpi_hdr_ok(const u8 *t, u32 avail);
#endif
