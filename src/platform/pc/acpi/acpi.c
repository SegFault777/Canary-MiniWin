/* SPDX-License-Identifier: GPL-3.0-only */
/* acpi.c -- the definitions of platform/pc/acpi/acpi.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "platform/pc/acpi/acpi.h"
#include "arch/i386/cpu/io.h"
#include "arch/i386/cpu/delay.h"
#include "platform/acpi/tables.h"
#include "arch/i386/mm/paging.h"
#include "drivers/serial/serial.h"
#include "kernel/types.h"
#include "kernel/cpu.h"
#ifdef MW_AARCH64
/* 1.1-alpha-15-w: no ACPI tables to walk on QEMU's virt machine: power-off is a PSCI call (SYSTEM_OFF). */
void acpi_poweroff(void) { mw_psci(0x84000008u); }
#else

static const u8 *acpi_scan(u32 from, u32 to) {
    for (u32 a = from; a + 20 <= to; a += 16) {
        const u8 *p = (const u8 *)a;
        if (p[0] != 'R' || p[1] != 'S' || p[2] != 'D' || p[3] != ' ' || p[4] != 'P' || p[5] != 'T' || p[6] != 'R' || p[7] != ' ') continue;
        u8 sum = 0;
        for (int i = 0; i < 20; i++) sum = (u8)(sum + p[i]);
        if (sum == 0) return p;
    }
    return 0;
}

/* Reads the (SLP_TYPa, SLP_TYPb) pair out of the DSDT's _S5 package. 1 = found. */
static int acpi_find_s5(const u8 *dsdt, u16 *typa, u16 *typb) {
    u32 len = acpi_u32(dsdt + 4);
    for (u32 i = 36; i + 10 < len; i++) {
        if (dsdt[i] != '_' || dsdt[i + 1] != 'S' || dsdt[i + 2] != '5' || dsdt[i + 3] != '_') continue;
        if (!(dsdt[i - 1] == 0x08 || (dsdt[i - 1] == '\\' && i >= 2 && dsdt[i - 2] == 0x08))) continue;   /* a Name () definition, not a reference */
        const u8 *p = dsdt + i + 4;
        if (*p++ != 0x12) continue;                                   /* PackageOp */
        p += ((*p >> 6) & 3) + 1;                                     /* PkgLength: 1 + (top two bits) bytes */
        p++;                                                          /* NumElements */
        u16 v[2];
        for (int k = 0; k < 2; k++) {
            if (*p == 0x0A) p++;                                      /* BytePrefix: the next byte is the value */
            v[k] = *p++;                                              /* (ZeroOp / OneOp are the value themselves) */
        }
        *typa = v[0]; *typb = v[1];
        return 1;
    }
    return 0;
}

static int acpi_under_hypervisor(void) {
#ifndef MW_X86_64                                                 /* (every x86-64 CPU has CPUID) */
    u32 f1, f2;                                                       /* CPUID exists iff EFLAGS.ID (bit 21) can be flipped */
    __asm__ volatile ("pushfl; pushfl; popl %0; movl %0, %1; xorl $0x200000, %0; pushl %0; popfl; pushfl; popl %0; popfl"
                      : "=&r"(f1), "=&r"(f2) : : "cc");
    if (!((f1 ^ f2) & 0x200000u)) return 0;
#endif
    u32 a = 1, b, c, d;
    __asm__ volatile ("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    return (c >> 31) & 1;                                             /* "running under a hypervisor" */
}

/* The S5 ("soft off") sequence, once the FADT's registers and the DSDT's _S5 package are known. */
static int acpi_s5_off(u16 pm1a, u16 pm1b, u16 smi, u8 enable, const u8 *dsdt) {
    u16 typa, typb;
    if (!dsdt || !pm1a || !acpi_table_ok(dsdt, "DSDT") || !acpi_find_s5(dsdt, &typa, &typb)) return 0;
    if (!(inw(pm1a) & 1) && smi && enable) {                      /* not in ACPI mode yet: ask the firmware (SMI) to switch */
        outb(smi, enable);
        (void)MW_WAIT_US(inw(pm1a) & 1, 3000000);                 /* the ACPI specification allows the firmware up to 3 seconds to switch modes */
    }
    serial_puts("[ACPI] S5 power-off\n");
    outw(pm1a, (u16)((typa << 10) | (1u << 13)));
    if (pm1b) outw(pm1b, (u16)((typb << 10) | (1u << 13)));
    delay_ms(1000);                                               /* give the chipset a moment to cut power */
    return 1;
}

/* Tries to power the machine off. Returns only if every method failed. 1.1-alpha-15-y: the registers come from the tables platform/acpi/tables.c has already read and checked (the RSDP was
 * given by the UEFI loader or found at boot); only if that read found nothing is the old scan of the BIOS areas tried. */
void acpi_poweroff(void) {
    const acpi_info_t *ai = acpi_info();
    if (ai->ok && ai->has_fadt && !ai->hw_reduced && ai->dsdt && ai->dsdt < 0xFFFFF000ull)
        (void)acpi_s5_off((u16)ai->pm1a_cnt, (u16)ai->pm1b_cnt, (u16)ai->smi_cmd, ai->acpi_enable, (const u8 *)(unsigned long)ai->dsdt);
    else {
        /* The BIOS data area (0x40E holds the EBDA segment) is in page 0, which paging.h leaves NOT PRESENT so that a null pointer faults --
         * reading it straight crashed the kernel with a page fault, so `off` never powered anything off (1.1-alpha-11 regression, caught by
         * tools/test/qemu_power.py). Open the page for this one read, then close it again. */
        paging_unguard((void *)0);
        u16 ebda_seg = *(volatile u16 *)0x40E;
        paging_guard((void *)0);
        const u8 *rsdp = 0;
        if (ebda_seg >= 0x8000u && ebda_seg < 0xA000u) rsdp = acpi_scan((u32)ebda_seg << 4, ((u32)ebda_seg << 4) + 1024);
        if (!rsdp) rsdp = acpi_scan(0xE0000u, 0x100000u);
        if (rsdp) {
            const u8 *rsdt = (const u8 *)acpi_u32(rsdp + 16);
            if (rsdt && acpi_table_ok(rsdt, "RSDT")) {
                u32 n = (acpi_u32(rsdt + 4) - 36) / 4;
                for (u32 i = 0; i < n; i++) {
                    const u8 *fadt = (const u8 *)acpi_u32(rsdt + 36 + 4 * i);
                    if (!fadt || !acpi_table_ok(fadt, "FACP") || acpi_u32(fadt + 4) < 72) continue;
                    u32 dsdt_addr = acpi_u32(fadt + 40);
                    if (dsdt_addr == 0 && acpi_u32(fadt + 4) >= 148 && acpi_u32(fadt + 144) == 0) dsdt_addr = acpi_u32(fadt + 140);   /* X_DSDT */
                    (void)acpi_s5_off((u16)acpi_u32(fadt + 64), (u16)acpi_u32(fadt + 68), (u16)acpi_u32(fadt + 48), fadt[52], (const u8 *)dsdt_addr);
                }
            }
        }
    }
    if (acpi_under_hypervisor()) {
        serial_puts("[ACPI] falling back to hypervisor power-off ports\n");
        outw(0x604, 0x2000);       /* QEMU (PIIX4 PM / ICH9 PM) */
        outw(0xB004, 0x2000);      /* Bochs and older QEMU */
        outw(0x4004, 0x3400);      /* VirtualBox */
    }
}
#endif
