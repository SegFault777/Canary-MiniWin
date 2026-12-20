/* SPDX-License-Identifier: GPL-3.0-only */
/* sysinfo.c -- the definitions of kernel/core/sysinfo.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "kernel/core/sysinfo.h"
#include "arch/i386/cpu/delay.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/bus/pci/pci.h"
#include "kernel/types.h"

u32 sysinfo_boot_s = 0;                            /* wall-clock seconds-of-day at the end of boot, for the uptime */

/* ---- CPUID / TSC ---- */
static int sysinfo_has_cpuid(void) {
#if defined(MW_AARCH64)
    return 0;                                             /* no CPUID on this architecture */
#elif defined(MW_X86_64)
    return 1;                                             /* every x86-64 CPU has CPUID */
#else
    u32 f1, f2;                                           /* CPUID exists iff EFLAGS.ID (bit 21) can be flipped (see acpi.h) */
    __asm__ volatile ("pushfl; pushfl; popl %0; movl %0, %1; xorl $0x200000, %0; pushl %0; popfl; pushfl; popl %0; popfl"
                      : "=&r"(f1), "=&r"(f2) : : "cc");
    return ((f1 ^ f2) & 0x200000u) != 0;
#endif
}

static int sysinfo_cpuid_ok = -1;                         /* -1 = not probed yet */

int sysinfo_tsc_ok = 0;

void sysinfo_probe(void) {
    if (sysinfo_cpuid_ok >= 0) return;
    sysinfo_cpuid_ok = sysinfo_has_cpuid();
    if (sysinfo_cpuid_ok) {
        u32 a, b, c, d;
        sysinfo_cpuid(1, &a, &b, &c, &d);
        sysinfo_tsc_ok = (d >> 4) & 1;                    /* the TSC feature bit */
    }
}

/* Writes the CPU's name into out[49]: the brand string where the CPU has one (CPUID 80000002h-4h), else the vendor string
 * (e.g. "GenuineIntel") with the family number, else "unknown". Leading blanks (Intel pads) are removed. */
void sysinfo_cpu_name(char *out) {
    sysinfo_probe();
    out[0] = 0;
    if (!sysinfo_cpuid_ok) { const char *u = "unknown (no CPUID)"; for (int i = 0; ; i++) { out[i] = u[i]; if (!u[i]) break; } return; }
    u32 a, b, c, d;
    sysinfo_cpuid(0x80000000u, &a, &b, &c, &d);
    if (a >= 0x80000004u) {
        char raw[49];
        for (int k = 0; k < 3; k++) {
            sysinfo_cpuid(0x80000002u + (u32)k, &a, &b, &c, &d);
            u32 r[4] = { a, b, c, d };
            for (int j = 0; j < 16; j++) raw[k * 16 + j] = (char)(r[j / 4] >> (8 * (j % 4)));
        }
        raw[48] = 0;
        int s = 0, n = 0;
        while (raw[s] == ' ') s++;
        while (raw[s] && n < 48) out[n++] = raw[s++];
        while (n > 0 && out[n - 1] == ' ') n--;
        out[n] = 0;
        return;
    }
    sysinfo_cpuid(0, &a, &b, &c, &d);                     /* the vendor string is EBX, EDX, ECX */
    u32 v[3] = { b, d, c };
    int n = 0;
    for (int i = 0; i < 12; i++) out[n++] = (char)(v[i / 4] >> (8 * (i % 4)));
    out[n] = 0;
}

/* The TSC frequency in MHz, measured against the PIT over 20 ms (costs those 20 ms). 0 = no TSC. Under a hypervisor this is the
 * speed the virtual CPU runs at, not the host's marketing number. */
u32 sysinfo_cpu_mhz(void) {
    sysinfo_probe();
    if (!sysinfo_tsc_ok) return 0;
    u32 t0 = sysinfo_tsc32();
    delay_ms(20);
    u32 t1 = sysinfo_tsc32();
    return (t1 - t0) / 20000u;                            /* cycles per 20 ms / 20000 = MHz; no 64-bit division in this kernel */
}

/* ---- CPU load: share of each main-loop pass spent working (see the header comment) ---- */
u32 sysinfo_work = 0;

u32 sysinfo_total = 0;           /* decaying sums, ~32 passes of memory */

/* 0..100, or -1 if the machine has no TSC / nothing has been measured yet */
int sysinfo_cpu_load(void) {
    if (!sysinfo_tsc_ok || sysinfo_total == 0) return -1;
    return (int)(sysinfo_work / (sysinfo_total / 100u + 1u));
}

static int sysinfo_vbe_ok(void) {
    const u8 *p = (const u8 *)SYSINFO_VBE_INFO;
    return p[0] == 'V' && p[1] == 'E' && p[2] == 'S' && p[3] == 'A';
}

/* Video memory in KB as the BIOS reports it (TotalMemory counts 64 KB blocks); 0 = unknown. */
u32 sysinfo_vram_kb(void) {
    if (!sysinfo_vbe_ok()) return 0;
    return (u32)(*(const u16 *)(SYSINFO_VBE_INFO + 0x12)) * 64u;
}

/* A readable name for the display adapter: the well-known virtual adapters by PCI id, otherwise "<vendor> <device id>" for the
 * first PCI device of class 03 (display), else the VESA OEM string, else "unknown". Writes into out[40]. */
void sysinfo_gpu_name(char *out) {
    static const char hexd[] = "0123456789ABCDEF";
    const pci_device_t *g = 0;
    for (int i = 0; i < pci_device_count; i++) if (pci_devices[i].class_code == 0x03) { g = &pci_devices[i]; break; }
    const char *name = 0;
    if (g) {
        u32 id = ((u32)g->vendor_id << 16) | g->device_id;
        switch (id) {
            case 0x12341111u: name = "QEMU/Bochs Standard VGA"; break;
            case 0x1B360100u: name = "QEMU QXL"; break;
            case 0x1AF41050u: name = "virtio-gpu"; break;
            case 0x80EEBEEFu: name = "VirtualBox Graphics"; break;
            case 0x15AD0405u: name = "VMware SVGA II"; break;
            default: break;
        }
        if (!name) {
            const char *vn = g->vendor_id == 0x10DE ? "NVIDIA" : g->vendor_id == 0x1002 ? "AMD" : g->vendor_id == 0x8086 ? "Intel" :
                             g->vendor_id == 0x1AF4 ? "virtio" : g->vendor_id == 0x15AD ? "VMware" : g->vendor_id == 0x80EE ? "VirtualBox" : "PCI";
            int n = 0;
            while (*vn && n < 20) out[n++] = *vn++;
            out[n++] = ' ';
            out[n++] = hexd[(g->vendor_id >> 12) & 15]; out[n++] = hexd[(g->vendor_id >> 8) & 15];
            out[n++] = hexd[(g->vendor_id >> 4) & 15];  out[n++] = hexd[g->vendor_id & 15];
            out[n++] = ':';
            out[n++] = hexd[(g->device_id >> 12) & 15]; out[n++] = hexd[(g->device_id >> 8) & 15];
            out[n++] = hexd[(g->device_id >> 4) & 15];  out[n++] = hexd[g->device_id & 15];
            out[n] = 0;
            return;
        }
    }
    if (!name && sysinfo_vbe_ok()) {                      /* the adapter's own name for itself: a far pointer to a C string */
        u32 far = *(const u32 *)(SYSINFO_VBE_INFO + 6);
        const char *oem = (const char *)(((far >> 16) << 4) + (far & 0xFFFFu));
        if (far && (far >> 16) >= 0xC000u) {
            int n = 0;
            while (oem[n] >= 0x20 && oem[n] < 0x7F && n < 39) { out[n] = oem[n]; n++; }
            out[n] = 0;
            if (n) return;
        }
    }
    if (!name) name = "unknown";
    int n = 0;
    while (name[n] && n < 39) { out[n] = name[n]; n++; }
    out[n] = 0;
}

/* ---- memory ---- */
/* The RAM the BIOS reported in KB (src/arch/i386/boot/stage2.asm's INT 15h E801h probe leaves it at 0x9200); 0 = none. */
u32 sysinfo_ram_kb(void) { return *(const u32 *)(unsigned long)MW_BIOS_RAMKB; }

/* The RAM the kernel has set aside for itself in KB: everything below the end of the fixed regions (memmap.h). Reserved, not
 * necessarily touched -- there is no allocator to count real use. */
u32 sysinfo_ram_reserved_kb(void) { return MW_MWP_END / 1024u; }

