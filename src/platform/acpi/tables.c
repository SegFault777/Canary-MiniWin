/* SPDX-License-Identifier: GPL-3.0-only */
/* tables.c -- the definitions of platform/acpi/tables.h. See there for what is checked and why. */
#include "platform/acpi/tables.h"
#include "drivers/serial/serial.h"

/* The 32-bit BIOS kernel has a 512 KB budget with a few KB to spare (build.sh: 1024 sectors): it reads what it uses -- the FADT (shutdown, the PS/2 question) and the HPET (a clock) -- and nothing else, and says
 * little. The 64-bit x86 and AArch64 kernels, booted by UEFI with no such budget, read and report the interrupt controllers, the PCI window, the serial console and the timer too (MW_ACPI_FULL). */
#if defined(MW_X86_64) || defined(MW_AARCH64)
#define MW_ACPI_FULL 1
#endif
static acpi_info_t info;
static const acpi_hdr_t *tab[ACPI_MAX_TABLES];
static u32 ntab;

static u16 rd16(const u8 *p) { return (u16)(p[0] | (p[1] << 8)); }
static u32 rd32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static u64 rd64(const u8 *p) { return (u64)rd32(p) | ((u64)rd32(p + 4) << 32); }
static int sigeq(const char *a, const char *b) { return a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && a[3] == b[3]; }

static void say(const char *s) { serial_puts(s); }
static void say_sig(const char *s) { for (int i = 0; i < 4; i++) serial_putc((s[i] >= ' ' && s[i] < 127) ? s[i] : '?'); }

int acpi_hdr_ok(const u8 *t, u32 avail) {
    if (avail < sizeof(acpi_hdr_t)) return 0;
    for (int i = 0; i < 4; i++) if (!((t[i] >= 'A' && t[i] <= 'Z') || (t[i] >= '0' && t[i] <= '9') || t[i] == '_')) return 0;
    u32 len = rd32(t + 4);
    if (len < sizeof(acpi_hdr_t) || len > 0x100000u || len > avail) return 0;
    u8 sum = 0;
    for (u32 i = 0; i < len; i++) sum = (u8)(sum + t[i]);
    return sum == 0;
}

static int rsdp_ok(const u8 *p, u8 *rev) {
    static const char sg[8] = { 'R', 'S', 'D', ' ', 'P', 'T', 'R', ' ' };
    for (int i = 0; i < 8; i++) if (p[i] != (u8)sg[i]) return 0;
    u8 sum = 0;
    for (int i = 0; i < 20; i++) sum = (u8)(sum + p[i]);
    if (sum) return 0;
    *rev = p[15];
    if (p[15] >= 2) {                                                   /* revision 2+: the length field and the extended checksum over it */
        u32 len = rd32(p + 20);
        if (len < 36 || len > 4096) return 0;
        sum = 0;
        for (u32 i = 0; i < len; i++) sum = (u8)(sum + p[i]);
        if (sum) return 0;
    }
    return 1;
}

u64 acpi_find_rsdp_bios(void) {
#if defined(MW_AARCH64)
    return 0;
#else
    u8 rev;
    volatile u16 *bda_ebda = (volatile u16 *)(unsigned long)0x40E;           /* (page 0 is mapped until paging_init(): this runs before it) */
    u32 ebda = (u32)(*bda_ebda) << 4;                      /* the BIOS data area says where the EBDA is */
    if (ebda >= 0x80000u && ebda < 0xA0000u)
        for (u32 a = ebda; a < ebda + 1024 && a + 36 <= 0xA0000u; a += 16) if (rsdp_ok((const u8 *)(unsigned long)a, &rev)) return a;
    for (u32 a = 0xE0000u; a + 36 <= 0x100000u; a += 16) if (rsdp_ok((const u8 *)(unsigned long)a, &rev)) return a;
    return 0;
#endif
}

static void add_table(u64 addr, const char *via) {
    if (addr == 0 || addr > 0xFFFFFFF0ull) { say("[ACPI] "); say(via); say(": a table above 4 GB or at 0 is skipped\n"); return; }
    const u8 *t = (const u8 *)(unsigned long)addr;
    if (ntab >= ACPI_MAX_TABLES) return;
    if (rd32(t + 4) > 0x100000u || !acpi_hdr_ok(t, 0x100000u)) {
        say("[ACPI] "); say(via); say(": the table at 0x"); serial_put_hex32((u32)addr); say(" ("); say_sig((const char *)t); say(") fails its checks, skipped\n"); return;
    }
    tab[ntab++] = (const acpi_hdr_t *)t;
}

const acpi_hdr_t *acpi_table(const char *sig, u32 nth) {
    for (u32 i = 0; i < ntab; i++) if (sigeq(tab[i]->sig, sig) && nth-- == 0) return tab[i];
    return 0;
}
const acpi_info_t *acpi_info(void) { return &info; }

#ifdef MW_ACPI_FULL
static void parse_madt(const acpi_hdr_t *h) {
    const u8 *t = (const u8 *)h; u32 len = h->length;
    if (len < 44) return;
    info.has_madt = 1; info.lapic_addr = rd32(t + 36); info.pcat_compat = rd32(t + 40) & 1u;
    for (u32 off = 44; off + 2 <= len;) {
        u8 type = t[off], l = t[off + 1];
        if (l < 2 || off + l > len) { say("[ACPI] MADT: an entry overruns the table, the rest is ignored\n"); break; }
        const u8 *e = t + off;
        if (type == 0 && l >= 8) { if (rd32(e + 4) & 3u) info.ncpus++; }                              /* enabled, or can be enabled */
        else if (type == 1 && l >= 12 && info.nioapic < ACPI_MAX_IOAPIC) { acpi_ioapic_t *io = &info.ioapic[info.nioapic++]; io->id = e[2]; io->addr = rd32(e + 4); io->gsi_base = rd32(e + 8); }
        else if (type == 2 && l >= 10 && info.niso < ACPI_MAX_ISO) { acpi_iso_t *o = &info.iso[info.niso++]; o->bus = e[2]; o->source = e[3]; o->gsi = rd32(e + 4); o->flags = rd16(e + 8); }
        else if (type == 5 && l >= 12) info.lapic_addr = rd64(e + 4);                                    /* a 64-bit override of the local APIC address */
        else if (type == 0xB && l >= 76) { if (!info.gicc_base) info.gicc_base = rd64(e + 32); if (!info.gicr_base) info.gicr_base = rd64(e + 60); info.ncpus++; }   /* GICC */
        else if (type == 0xC && l >= 24) { info.gicd_base = rd64(e + 8); info.gic_version = e[20]; }     /* GICD */
        else if (type == 0xE && l >= 16) { if (!info.gicr_base) { info.gicr_base = rd64(e + 4); info.gicr_length = rd32(e + 12); } }   /* GICR */
        off += l;
    }
}
#endif

#ifdef MW_ACPI_FULL
static void parse_mcfg(const acpi_hdr_t *h) {
    const u8 *t = (const u8 *)h;
    for (u32 off = 44; off + 16 <= h->length && info.necam < ACPI_MAX_ECAM; off += 16) {
        acpi_ecam_t *e = &info.ecam[info.necam++];
        e->base = rd64(t + off); e->segment = rd16(t + off + 8); e->bus_first = t[off + 10]; e->bus_last = t[off + 11];
    }
}
#endif

#ifdef MW_ACPI_FULL
static void parse_spcr(const acpi_hdr_t *h) {
    const u8 *t = (const u8 *)h;
    if (h->length < 52) return;
    info.has_spcr = 1; info.uart_type = t[36]; info.uart_space = t[40]; info.uart_width = t[41]; info.uart_base = rd64(t + 44);
}
#endif

#ifdef MW_ACPI_FULL
static void parse_gtdt(const acpi_hdr_t *h) {
    const u8 *t = (const u8 *)h;
    if (h->length < 64) return;
    info.has_gtdt = 1; info.timer_gsiv = rd32(t + 56); info.timer_flags = rd32(t + 60);
}
#endif

static void parse_fadt(const acpi_hdr_t *h) {
    const u8 *t = (const u8 *)h; u32 len = h->length;
    if (len < 116) return;
    info.has_fadt = 1; info.fadt_rev = h->revision; info.fadt_flags = rd32(t + 112); info.sci_int = rd16(t + 46); info.smi_cmd = rd32(t + 48); info.acpi_enable = t[52];
    info.pm1a_cnt = rd32(t + 64); info.pm1b_cnt = rd32(t + 68); info.pm_tmr_port = rd32(t + 76); info.pm_tmr_32 = (info.fadt_flags >> 8) & 1u;
    info.hw_reduced = (info.fadt_flags >> 20) & 1u;
    info.dsdt = rd32(t + 40);
    if (len >= 110) info.iapc_boot_arch = rd16(t + 109);
    if (len >= 131) info.arm_boot_arch = rd16(t + 129);
    if (len >= 129) { info.reset_space = t[116]; info.reset_addr = rd64(t + 120); info.reset_value = t[128]; }
    if (len >= 148 && rd64(t + 140)) info.dsdt = rd64(t + 140);
    if (info.hw_reduced) { info.pm_tmr_port = 0; info.pm1a_cnt = info.pm1b_cnt = 0; }                  /* a hardware-reduced platform has none of the fixed registers, whatever the fields say */
}

static void parse_hpet(const acpi_hdr_t *h) {
    const u8 *t = (const u8 *)h;
    if (h->length < 56 || t[40] != 0) return;                                                           /* the base address must be in memory space */
    info.has_hpet = 1; info.hpet_base = rd64(t + 44); info.hpet_min_tick = rd16(t + 53);
}

int acpi_tables_init(u64 rsdp_phys) {
    if (info.ok) return 1;
    ntab = 0;
    if (!rsdp_phys) rsdp_phys = acpi_find_rsdp_bios();
    if (!rsdp_phys || rsdp_phys > 0xFFFFFFF0ull) { say("[ACPI] no RSDP: the kernel keeps its defaults\n"); return 0; }
    const u8 *p = (const u8 *)(unsigned long)rsdp_phys; u8 rev = 0;
    if (!rsdp_ok(p, &rev)) { say("[ACPI] the RSDP at 0x"); serial_put_hex32((u32)rsdp_phys); say(" fails its checks: the kernel keeps its defaults\n"); return 0; }
    info.rsdp = rsdp_phys; info.rsdp_revision = rev;
    for (int i = 0; i < 6; i++) info.oem[i] = (p[9 + i] >= ' ' && p[9 + i] < 127) ? (char)p[9 + i] : ' ';
    info.oem[6] = 0;
    u64 root = 0; int x64 = 0;
    if (rev >= 2 && rd64(p + 24)) { root = rd64(p + 24); x64 = 1; } else root = rd32(p + 16);
    if (!root || root > 0xFFFFFFF0ull) { say("[ACPI] the root table is missing or above 4 GB\n"); return 0; }
    const u8 *r = (const u8 *)(unsigned long)root;
    if (!acpi_hdr_ok(r, 0x100000u) || !((x64 && r[0] == 'X' && r[1] == 'S' && r[2] == 'D' && r[3] == 'T') || (!x64 && r[0] == 'R' && r[1] == 'S' && r[2] == 'D' && r[3] == 'T'))) {
        say("[ACPI] the root table fails its checks: the kernel keeps its defaults\n"); return 0;
    }
    info.xsdt = x64;
    u32 esz = x64 ? 8u : 4u, n = (rd32(r + 4) - 36u) / esz;
    if (n > 128u) { say("[ACPI] the root table lists more than 128 tables; only the first 128 are read\n"); n = 128u; }
    for (u32 i = 0; i < n; i++) add_table(x64 ? rd64(r + 36 + i * 8) : rd32(r + 36 + i * 4), x64 ? "XSDT" : "RSDT");
    info.ok = 1; info.ntables = ntab;
    for (u32 i = 0; i < ntab; i++) {
        const acpi_hdr_t *h = tab[i];
#ifdef MW_ACPI_FULL
        if (sigeq(h->sig, "APIC") && !info.has_madt) parse_madt(h);
        else if (sigeq(h->sig, "MCFG") && !info.necam) parse_mcfg(h);
        else if (sigeq(h->sig, "SPCR") && !info.has_spcr) parse_spcr(h);
        else if (sigeq(h->sig, "GTDT") && !info.has_gtdt) parse_gtdt(h);
        else
#endif
        if (sigeq(h->sig, "FACP") && !info.has_fadt) parse_fadt(h);
        else if (sigeq(h->sig, "HPET") && !info.has_hpet) parse_hpet(h);
    }
#ifdef MW_ACPI_FULL
    say("[ACPI] rev "); serial_put_dec(rev); say(", "); say(x64 ? "XSDT" : "RSDT"); say(", "); serial_put_dec(ntab); say(" tables, OEM "); say(info.oem); say(":");
    for (u32 i = 0; i < ntab; i++) { serial_putc(' '); say_sig(tab[i]->sig); }
    say("\n");
    if (info.has_madt) { say("[ACPI] MADT: "); serial_put_dec(info.ncpus); say(" cpu(s), "); serial_put_dec(info.nioapic); say(" IOAPIC(s), "); serial_put_dec(info.niso); say(" override(s), lapic 0x"); serial_put_hex32((u32)info.lapic_addr);
        if (info.gicd_base) { say(", GICv"); serial_put_dec(info.gic_version); say(" distributor 0x"); serial_put_hex32((u32)info.gicd_base); } say("\n"); }
    if (info.necam) { say("[ACPI] MCFG: ECAM 0x"); serial_put_hex32((u32)info.ecam[0].base); say(" buses "); serial_put_dec(info.ecam[0].bus_first); say("-"); serial_put_dec(info.ecam[0].bus_last); say("\n"); }
    if (info.has_spcr) { say("[ACPI] SPCR: UART type "); serial_put_dec(info.uart_type); say(" at 0x"); serial_put_hex32((u32)info.uart_base); say("\n"); }
    if (info.has_gtdt) { say("[ACPI] GTDT: timer interrupt "); serial_put_dec(info.timer_gsiv); say("\n"); }
    if (info.has_hpet) { say("[ACPI] HPET at 0x"); serial_put_hex32((u32)info.hpet_base); say("\n"); }
    if (info.has_fadt) { say("[ACPI] FADT: flags 0x"); serial_put_hex32(info.fadt_flags); say(info.hw_reduced ? " (hardware-reduced)" : ""); say(", PM timer port 0x"); serial_put_hex32(info.pm_tmr_port);
        say(", iapc 0x"); serial_put_hex16(info.iapc_boot_arch); say(", arm 0x"); serial_put_hex16(info.arm_boot_arch); say("\n"); }
#endif
    return 1;
}
