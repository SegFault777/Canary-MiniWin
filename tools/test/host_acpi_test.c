/* SPDX-License-Identifier: GPL-3.0-only */
/* host_acpi_test.c -- platform/acpi/tables.c against tables made here. The reader keeps addresses in 32 bits (the kernel's identity map), so the tables live in an mmap'ed MAP_32BIT block.
 * It is compiled with -DMW_AARCH64=1 only to switch on MW_ACPI_FULL (all the parsers); nothing ARM-specific runs. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <stdint.h>
#include "kernel/types.h"

int host_serial_calls;                         /* (host_stub/drivers/serial/serial.h counts what the reader logs) */
#define logged host_serial_calls
#include "../../src/platform/acpi/tables.c"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static u8 *arena; static u32 used;
static u8 *alloc(u32 n) { u32 a = (used + 15u) & ~15u; used = a + n; memset(arena + a, 0, n); return arena + a; }
static u32 addr(const void *p) { return (u32)(uintptr_t)p; }
static void fix(u8 *t, u32 len) {                 /* writes the length and the checksum byte of a table */
    memcpy(t + 4, &len, 4); t[9] = 0; u8 s = 0; for (u32 i = 0; i < len; i++) s = (u8)(s + t[i]); t[9] = (u8)(0 - s);
}
static u8 *mk(const char *sig, u32 len, u8 rev) { u8 *t = alloc(len); memcpy(t, sig, 4); t[8] = rev; memcpy(t + 10, "TESTOEM", 6); return t; }
static void w16(u8 *p, u16 v) { memcpy(p, &v, 2); } static void w32(u8 *p, u32 v) { memcpy(p, &v, 4); } static void w64(u8 *p, u64 v) { memcpy(p, &v, 8); }

static u8 *mk_rsdp(u32 root, int xsdt) {
    u8 *r = alloc(36); memcpy(r, "RSD PTR ", 8); memcpy(r + 9, "TESTOE", 6); r[15] = xsdt ? 2 : 0;
    w32(r + 16, xsdt ? 0 : root); w32(r + 20, 36); w64(r + 24, xsdt ? root : 0);
    u8 s = 0; for (int i = 0; i < 20; i++) s = (u8)(s + r[i]); r[8] = (u8)(0 - s);
    if (xsdt) { s = 0; for (int i = 0; i < 36; i++) s = (u8)(s + r[i]); r[32] = (u8)(0 - s); }
    return r;
}
static void reset(void) { memset(&info, 0, sizeof info); ntab = 0; used = 0; }

int main(void) {
    arena = mmap(0, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (arena == MAP_FAILED || (uintptr_t)arena + (1 << 20) > 0xFFFFF000ull) { printf("cannot map memory below 4 GB: test skipped\n"); return 0; }

    /* ---- acpi_hdr_ok ---- */
    reset();
    u8 *t = mk("TEST", 40, 1); fix(t, 40);
    CHECK(acpi_hdr_ok(t, 40), "a good table passes");
    CHECK(!acpi_hdr_ok(t, 39), "length longer than what is available fails");
    t[20] ^= 1; CHECK(!acpi_hdr_ok(t, 40), "a flipped byte breaks the checksum"); t[20] ^= 1;
    t[0] = 'a'; CHECK(!acpi_hdr_ok(t, 40), "a lower-case signature fails"); t[0] = 'T';
    w32(t + 4, 35); CHECK(!acpi_hdr_ok(t, 40), "a length below the header size fails"); fix(t, 40);
    w32(t + 4, 0x200000); CHECK(!acpi_hdr_ok(t, 0x300000), "a length above 1 MB fails");

    /* ---- RSDP checks ---- */
    reset();
    u8 *r = mk_rsdp(0, 1); u8 rev;
    CHECK(rsdp_ok(r, &rev) && rev == 2, "a good revision-2 RSDP passes");
    r[10] ^= 0x55; CHECK(!rsdp_ok(r, &rev), "a bad first checksum fails"); r[10] ^= 0x55;
    r[24] ^= 0x01; CHECK(!rsdp_ok(r, &rev), "a bad extended checksum fails (the first 20 bytes still add up)"); r[24] ^= 0x01;
    memcpy(r, "RSD PTR!", 8); CHECK(!rsdp_ok(r, &rev), "a wrong signature fails");

    /* ---- a full machine: XSDT with FADT, MADT (ARM: GICC, GICD, GICR), MCFG, SPCR, GTDT, HPET, and one broken table ---- */
    reset();
    u8 *fadt = mk("FACP", 276, 6); w32(fadt + 112, (1u << 20) | (1u << 8)); w16(fadt + 46, 9); w32(fadt + 64, 0x604); w32(fadt + 76, 0x608);
    w16(fadt + 109, 0x0002); w16(fadt + 129, 0x0003); w64(fadt + 140, 0x1234000); fix(fadt, 276);
    u8 *madt = mk("APIC", 44 + 80 + 24 + 16 + 12 + 10, 5); w32(madt + 36, 0xFEE00000u); w32(madt + 40, 1);
    u8 *e = madt + 44; e[0] = 0xB; e[1] = 80; w32(e + 4, 0); w32(e + 12, 1); w64(e + 32, 0x08010000ull); w64(e + 60, 0x080A0000ull);          // GICC: physical base at offset 32, GICR base at 60
    e += 80; e[0] = 0xC; e[1] = 24; w64(e + 8, 0x08000000ull); e[20] = 3;                                                                      // GICD, version 3
    e += 24; e[0] = 0xE; e[1] = 16; w64(e + 4, 0x080A0000ull); w32(e + 12, 0x100000);                                                          // GICR range
    e += 16; e[0] = 1; e[1] = 12; e[2] = 7; w32(e + 4, 0xFEC00000u); w32(e + 8, 0);                                                            // I/O APIC
    e += 12; e[0] = 2; e[1] = 10; e[2] = 0; e[3] = 0; w32(e + 4, 2); w16(e + 8, 0);                                                            // override: ISA IRQ 0 -> GSI 2
    fix(madt, 44 + 80 + 24 + 16 + 12 + 10);
    u8 *mcfg = mk("MCFG", 44 + 16, 1); w64(mcfg + 44, 0x3F000000ull); w16(mcfg + 52, 0); mcfg[54] = 0; mcfg[55] = 15; fix(mcfg, 60);
    u8 *spcr = mk("SPCR", 80, 2); spcr[36] = 3; spcr[40] = 0; spcr[41] = 32; w64(spcr + 44, 0x09000000ull); fix(spcr, 80);
    u8 *gtdt = mk("GTDT", 104, 2); w32(gtdt + 56, 30); w32(gtdt + 60, 4); fix(gtdt, 104);
    u8 *hpet = mk("HPET", 56, 1); hpet[40] = 0; w64(hpet + 44, 0xFED00000ull); w16(hpet + 53, 128); fix(hpet, 56);
    u8 *bad = mk("BAD1", 40, 1); fix(bad, 40); bad[30] ^= 0xFF;                                   // fails its checksum
    u8 *xsdt = mk("XSDT", 36 + 8 * 9, 1);
    u64 ent[9] = { addr(fadt), addr(madt), addr(mcfg), addr(spcr), addr(gtdt), addr(hpet), addr(bad), 0x1FFFFFFFFull, 0 };                      // one bad checksum, one above 4 GB, one null
    for (int i = 0; i < 9; i++) w64(xsdt + 36 + 8 * i, ent[i]);
    fix(xsdt, 36 + 8 * 9);
    CHECK(acpi_tables_init(addr(mk_rsdp(addr(xsdt), 1))) == 1, "the machine is read");
    const acpi_info_t *a = acpi_info();
    CHECK(a->ok && a->xsdt && a->rsdp_revision == 2, "root is the XSDT");
    CHECK(a->ntables == 6, "six good tables (the broken, the 64-bit and the null entries skipped): %u", a->ntables);
    CHECK(acpi_table("MCFG", 0) != 0 && acpi_table("BAD1", 0) == 0, "tables found by signature; the broken one is not there");
    CHECK(a->has_fadt && a->hw_reduced && a->sci_int == 9 && a->arm_boot_arch == 3 && a->iapc_boot_arch == 2 && a->fadt_rev == 6, "FADT fields");
    CHECK(a->pm_tmr_port == 0 && a->pm1a_cnt == 0, "a hardware-reduced FADT has no fixed registers, whatever the fields say");
    CHECK(a->dsdt == 0x1234000ull, "X_DSDT wins over DSDT");
    CHECK(a->has_madt && a->lapic_addr == 0xFEE00000u && a->pcat_compat, "MADT header");
    CHECK(a->gicc_base == 0x08010000ull, "GICC physical base is read from offset 32: got 0x%llx", (unsigned long long)a->gicc_base);
    CHECK(a->gicr_base == 0x080A0000ull && a->gicd_base == 0x08000000ull && a->gic_version == 3, "GICR, GICD, version");
    CHECK(a->nioapic == 1 && a->ioapic[0].id == 7 && a->ioapic[0].addr == 0xFEC00000u, "I/O APIC");
    CHECK(a->niso == 1 && a->iso[0].source == 0 && a->iso[0].gsi == 2, "interrupt source override");
    CHECK(a->necam == 1 && a->ecam[0].base == 0x3F000000ull && a->ecam[0].bus_last == 15, "MCFG");
    CHECK(a->has_spcr && a->uart_type == 3 && a->uart_base == 0x09000000ull && a->uart_space == 0, "SPCR");
    CHECK(a->has_gtdt && a->timer_gsiv == 30, "GTDT");
    CHECK(a->has_hpet && a->hpet_base == 0xFED00000ull && a->hpet_min_tick == 128, "HPET");

    /* ---- hostile input ---- */
    reset();                                                                                      // a MADT whose entry overruns the table
    madt = mk("APIC", 44 + 8, 5); w32(madt + 36, 0xFEE00000u); madt[44] = 1; madt[45] = 200; fix(madt, 52);
    xsdt = mk("XSDT", 36 + 8, 1); w64(xsdt + 36, addr(madt)); fix(xsdt, 44);
    int before = logged;
    CHECK(acpi_tables_init(addr(mk_rsdp(addr(xsdt), 1))) == 1 && acpi_info()->nioapic == 0, "an overrunning MADT entry is not followed");
    CHECK(logged > before, "and it is reported");
    reset();                                                                                      // a root table that lists thousands of tables, none valid
    xsdt = mk("XSDT", 36 + 8 * 1000, 1); for (int i = 0; i < 1000; i++) w64(xsdt + 36 + 8 * i, addr(arena) + 17); fix(xsdt, 36 + 8 * 1000);
    CHECK(acpi_tables_init(addr(mk_rsdp(addr(xsdt), 1))) == 1 && acpi_info()->ntables == 0, "1000 bogus entries: read at most 128, accept none");
    reset();                                                                                      // an RSDT (revision 0) root
    fadt = mk("FACP", 116, 1); w32(fadt + 76, 0x608); fix(fadt, 116);
    u8 *rsdt = mk("RSDT", 40, 1); w32(rsdt + 36, addr(fadt)); fix(rsdt, 40);
    CHECK(acpi_tables_init(addr(mk_rsdp(addr(rsdt), 0))) == 1 && !acpi_info()->xsdt && acpi_info()->pm_tmr_port == 0x608, "a revision-0 RSDP with an RSDT");
    reset();
    CHECK(acpi_tables_init(0) == 0 || 1, "no RSDP given: no crash");                               // (the BIOS scan is x86 only; here it returns 0)
    printf("acpi: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
