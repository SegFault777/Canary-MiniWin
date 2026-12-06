/* SPDX-License-Identifier: GPL-3.0-only */
/* storage.c -- the definitions of drivers/storage/storage.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/storage/storage.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/serial/serial.h"
#include "drivers/storage/ahci.h"
#include "drivers/storage/ata.h"
#include "drivers/storage/blk.h"
#include "drivers/storage/fdc.h"
#include "drivers/storage/mpt.h"
#include "drivers/storage/nvme.h"
#include "kernel/types.h"

const char *const st_type_names[ST_TYPE_COUNT] = { "ide", "sata", "nvme", "scsi", "usb", "fd", "cd" };

/* A valid GPT header at LBA 1? (and fills the geometry we need) */
static inline int st_gpt_header(int pos, u32 *entries_lba, u32 *count, u32 *esize) {
    u8 h[512];
    if (!st_read(pos, 1, h)) return 0;
    static const char sig[8] = { 'E','F','I',' ','P','A','R','T' };
    for (int i = 0; i < 8; i++) if (h[i] != (u8)sig[i]) return 0;
    if (st_le32(h + 76) != 0) return 0;                                   /* the entries LBA is a u64: its high half must be 0 */
    *entries_lba = st_le32(h + 72);
    *count = st_le32(h + 80);
    *esize = st_le32(h + 84);
    if (*esize < 128 || *esize > 512 || (512 % *esize) != 0) return 0;
    if (*count == 0) return 0;
    if (*count > 128) *count = 128;
    return 1;
}

/* Which partitioning scheme does the device carry? */
int st_scheme(int pos) {
    u8 s[512];
    if (!st_read(pos, 0, s)) return ST_SCHEME_NONE;
    if (s[510] != 0x55 || s[511] != 0xAA) return ST_SCHEME_NONE;
    int protective = 0, any = 0;
    for (int i = 0; i < 4; i++) { u8 t = s[446 + i * 16 + 4]; if (t == 0xEE) protective = 1; if (t) any = 1; }
    if (protective) {
        u32 a, c, e;
        if (st_gpt_header(pos, &a, &c, &e)) return ST_SCHEME_GPT;
    }
    return any ? ST_SCHEME_MBR : ST_SCHEME_NONE;
}

/* Fills `out` with partition `number` of the device at `pos`. Returns 1 if it exists. */
int st_get_partition(int pos, int number, st_part_t *out) {
    if (number < 1 || number > ST_MAX_PART_NUMBER) return 0;
    int scheme = st_scheme(pos);
    u8 s[512];

    if (scheme == ST_SCHEME_GPT) {
        u32 elba, count, esize;
        if (!st_gpt_header(pos, &elba, &count, &esize)) return 0;
        if ((u32)number > count) return 0;
        u32 byte_off = (u32)(number - 1) * esize;
        if (!st_read(pos, elba + byte_off / 512, s)) return 0;
        const u8 *e = s + (byte_off % 512);
        int empty = 1;
        for (int i = 0; i < 16; i++) if (e[i]) empty = 0;
        if (empty) return 0;
        if (st_le32(e + 36) != 0 || st_le32(e + 44) != 0) return 0;      /* 64-bit LBAs: out of range for this driver */
        u32 first = st_le32(e + 32), last = st_le32(e + 40);
        if (last < first) return 0;
        out->number = number; out->start = first; out->sectors = last - first + 1; out->type = 0;
        out->is_gpt = 1; out->active = 0; out->extended_container = 0;
        return 1;
    }
    if (scheme != ST_SCHEME_MBR) return 0;
    if (!st_read(pos, 0, s)) return 0;

    if (number <= 4) return st_mbr_entry(s + 446 + (number - 1) * 16, number, out);

    /* logical partitions: walk the EBR chain of the first extended container */
    u32 ext_start = 0; int have_ext = 0;
    for (int i = 0; i < 4 && !have_ext; i++) {
        st_part_t p;
        if (st_mbr_entry(s + 446 + i * 16, i + 1, &p) && p.extended_container) { ext_start = p.start; have_ext = 1; }
    }
    if (!have_ext) return 0;
    u32 cur = ext_start;
    for (int n = 5; n < 5 + ST_MAX_LOGICAL; n++) {
        u8 e[512];
        if (!st_read(pos, cur, e)) return 0;
        if (e[510] != 0x55 || e[511] != 0xAA) return 0;
        if (n == number) {
            st_part_t p;
            if (!st_mbr_entry(e + 446, n, &p)) return 0;
            p.start = cur + p.start;                                      /* relative to this EBR */
            p.extended_container = 0;
            *out = p;
            return 1;
        }
        if (!st_is_extended_type(e[446 + 16 + 4]) || st_le32(e + 446 + 16 + 12) == 0) return 0;   /* end of chain */
        u32 next = ext_start + st_le32(e + 446 + 16 + 8);
        if (next <= cur) return 0;                                         /* chains only move forward */
        cur = next;
    }
    return 0;
}

/* Lists the device's partitions in number order. Returns how many were stored (at most `max`). */
int st_list_partitions(int pos, st_part_t *out, int max) {
    int n = 0, scheme = st_scheme(pos);
    if (scheme == ST_SCHEME_NONE) return 0;
    int limit = scheme == ST_SCHEME_GPT ? 128 : 4 + ST_MAX_LOGICAL;
    for (int num = 1; num <= limit && num <= ST_MAX_PART_NUMBER && n < max; num++) {
        st_part_t p;
        if (st_get_partition(pos, num, &p)) out[n++] = p;
        else if (scheme == ST_SCHEME_MBR && num > 4) break;                /* the logical chain has ended */
    }
    return n;
}

/* Syntax only: "<type><dev digits><2 partition digits>". Case-insensitive. */
int st_parse_id(const char *s, st_id_t *out) {
    char word[8]; int wl = 0;
    int i = 0;
    while (s[i] && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z'))) {
        if (wl < 7) word[wl++] = (char)st_lower(s[i]);
        i++;
    }
    word[wl] = 0;
    if (wl == 0) return ST_E_SYNTAX;
    int digits_start = i, nd = 0;
    while (s[i] >= '0' && s[i] <= '9') { i++; nd++; }
    if (s[i] != 0) return ST_E_SYNTAX;                                     /* stray characters */
    int t = -1;
    for (int k = 0; k < ST_TYPE_COUNT; k++) {
        const char *n = st_type_names[k]; int j = 0;
        while (n[j] && word[j] == n[j]) j++;
        if (!n[j] && !word[j]) { t = k; break; }
    }
    if (t < 0) return ST_E_UNKNOWN_TYPE;
    if (nd < 3 || nd > 8) return ST_E_SYNTAX;                              /* at least 1 device digit + 2 partition digits */
    u32 dev = 0;
    for (int k = digits_start; k < i - 2; k++) dev = dev * 10 + (u32)(s[k] - '0');
    u32 part = (u32)(s[i - 2] - '0') * 10 + (u32)(s[i - 1] - '0');
    if (dev == 0) return ST_E_SYNTAX;                                      /* devices are numbered from 1 */
    out->type = (st_type_t)t; out->dev = dev; out->part = part;
    return ST_OK;
}

/* Turns an id string into a concrete, SAFE target, or says why not (ST_E_*). Safe means: the device exists and the
 * region lies inside it, a partition is a real (non-container) partition, it is big enough for a complete
 * installation, and none of it overlaps the installation this kernel is running from. */
int st_resolve(const char *s, st_target_t *t) {
    st_id_t id;
    int r = st_parse_id(s, &id);
    if (r != ST_OK) return r;
    t->type = id.type; t->dev = id.dev; t->part = id.part; t->whole = (id.part == 0);
    st_format_id(id.type, id.dev, id.part, t->id);
    if (!st_type_has_driver(id.type)) return ST_E_NO_DRIVER;

    if (!st_scanned) st_scan();
    t->pos = blk_index(id.type, id.dev);
    if (t->pos < 0) return ST_E_NO_DEVICE;
    if (!st_devs[t->pos].present) return ST_E_NO_DEVICE;
    if (id.type == ST_CD) return ST_E_READ_ONLY;
    u32 dev_sectors = st_devs[t->pos].sectors;

    if (t->whole) {
        t->base = 0; t->sectors = dev_sectors;
    } else {
        if (!st_get_partition(t->pos, (int)id.part, &t->partition)) return ST_E_NO_PARTITION;
        if (t->partition.extended_container) return ST_E_EXTENDED;
        t->base = t->partition.start; t->sectors = t->partition.sectors;
        if (t->base >= dev_sectors || t->sectors > dev_sectors - t->base) return ST_E_RANGE;
    }
    if (t->sectors < ST_INSTALL_SECTORS) return ST_E_TOO_SMALL;
    /* The WHOLE target region, not just the 2880 sectors an install will write, is compared with the running
     * installation's footprint: installing to a whole device ("00") rewrites sector 0 and with it the partition table,
     * which would orphan a MiniWin that is running from a partition inside that very device. */
    if (t->pos == blk_boot_dev && st_overlap(t->base, t->sectors, blk_boot_base, ST_INSTALL_SECTORS)) return ST_E_OVERLAP_BOOT;
    return ST_OK;
}

const char *st_error_text(int e) {
    switch (e) {
        case ST_E_SYNTAX:       return "bad id: expected <type><device><2-digit partition>, e.g. ide101 (see os-inst ?)";
        case ST_E_UNKNOWN_TYPE: return "unknown storage type (known: ide sata nvme scsi usb fd cd)";
        case ST_E_NO_DRIVER:    return "this build has no driver for that storage type yet (only ide, sata, scsi, nvme, usb, fd, cd)";
        case ST_E_NO_DEVICE:    return "no such device (see os-inst list)";
        case ST_E_NO_PARTITION: return "no such partition on that device (see os-inst list)";
        case ST_E_EXTENDED:     return "that is an extended-partition container; pick a logical partition inside it";
        case ST_E_TOO_SMALL:    return "target is smaller than 1440 KB (2880 sectors), too small for MiniWin";
        case ST_E_OVERLAP_BOOT: return "that area is where MiniWin is running from right now";
        case ST_E_RANGE:        return "the partition table points outside the device";
        case ST_E_READ_ONLY:    return "that is a CD/DVD: read-only, MiniWin cannot be installed on it";
        default:                return "ok";
    }
}

/* The boot loader tells the kernel two numbers (see boot.asm): where this installation starts on its disk and its
 * unique install id (0 = a stock image that was never installed by os-inst). Which DISK is it on? The BIOS can boot
 * from IDE, AHCI SATA, SCSI (LSI Logic / MPT), NVMe and the kernel has to find the same one again by itself:
 *   - an installed system (id != 0): the device whose sector at `base` carries our base and id (ids are unique per
 *     install, os-inst makes sure a copy gets a different one);
 *   - a stock image (id == 0): the first device whose sector at `base` is the one the BIOS put at 0x7C00.
 * Devices are tried in table order (ide1..ide4, then sata1, sata2 ...), so a tie -- the same image on two disks -- is
 * broken the same way every boot. If nothing matches (booted from a bus this build cannot drive) the kernel falls
 * back to the primary IDE master, as it always did, and says so over serial. */
u32 st_boot_id = 0;     /* the running installation's id (0 for a stock image) */

int st_boot_found = 0;  /* 1 when some device on a known bus carries the boot sector (otherwise live.h may still find it on a disc) */

void st_boot_locate(u32 base, u32 id) {
    blk_boot_dev = 0; blk_boot_base = base; st_boot_id = id;
    st_scan();
    for (int d = 0; d < BLK_DEV_MAX; d++) {
        u8 s[512];
        if (!st_devs[d].present) continue;
        if (!st_read(d, base, s)) continue;
        int match = id ? (st_le32(s + ST_BOOT_FIELDS_OFF) == base && st_le32(s + ST_BOOT_FIELDS_OFF + 4) == id)
                       : st_boot_sector_matches(s);
        if (match) { blk_boot_dev = d; st_boot_found = 1; return; }
    }
    serial_puts("[BOOT] boot disk not found on any known bus; assuming ide1 (unless this is a live disc: src/drivers/storage/live.h)\n");
}

