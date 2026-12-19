/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef STORAGE_H
#define STORAGE_H
#include "arch/i386/cpu/io.h"
#include "arch/i386/mm/memmap.h"
#include "kernel/types.h"
#include "drivers/storage/blk.h"

/* storage.h -- which storage devices exist, how they are partitioned, and the "storage id" that names one of
 * their partitions (the argument of the terminal's `os-inst`). Nothing here WRITES to a disk; installing is
 * os_inst.h's job, and it leans on this file to decide, safely, WHERE.
 *
 * ---- Storage ids ----------------------------------------------------------------------------------------------
 *      <type><device number><partition number, always 2 digits>
 *   type    one of ide / sata / nvme / scsi / usb
 *   device  1-based, counted within its type (any number of digits)
 *   part    01, 02, 03 ... = the partition with that number; 00 = the WHOLE device (no partition table involved)
 *   examples: "sata103" = the 1st SATA device, partition 3.   "ide200" = the whole 2nd IDE device.
 *   The last two digits are always the partition, so "nvme1205" is device 12 partition 05 -- a one-digit
 *   device number is just the common case.
 *
 * ---- What this build can actually reach ------------------------------------------------------------------------
 *   `ide`: the legacy ATA ports, four positions numbered by where the disk is plugged in (ide1 = primary master,
 *   ide2 = primary slave, ide3 = secondary master, ide4 = secondary slave -- numbered by POSITION, not by order of
 *   appearance, so an id keeps meaning the same drive when another one is added).
 *   `sata`: SATA disks behind an AHCI controller (ahci.h), numbered in discovery order: sata1 is the first disk of
 *   the first controller's lowest port. (Unlike IDE this number can shift when a disk is added or removed.)
 *   `scsi`: disks behind an LSI Logic / MPT controller (mpt.h: VMware and VirtualBox "LSI Logic", QEMU mptsas1068),
 *   numbered the same way: controller by controller, SCSI target id by target id.
 *   `nvme`: NVM Express SSDs (nvme.h), namespace 1 of each controller: nvme1, nvme2, ... in discovery order.
 *   `usb`: USB mass storage (usb/msc.h), xHCI, EHCI and OHCI: usb1, usb2, ... in the order the drives were plugged in.
 *   A type name this build cannot drive would still parse, so an id gets a precise answer instead of "syntax
 *   error", and would be reported as "no driver in this build".
 *
 * ---- Partition numbers -----------------------------------------------------------------------------------------
 *   MBR: 01-04 = the four primary entries (by table position), 05, 06 ... = logical partitions inside the
 *        extended partition, in chain order (the same convention Linux uses). The extended container itself is
 *        listed but is not a place to install.
 *   GPT: the partition's entry number (entries 1 and 3 in use -> partitions 01 and 03). Detected through the
 *        protective MBR (type 0xEE) plus a valid "EFI PART" header; only 32-bit LBAs are supported.
 */

extern const char *const st_type_names[ST_TYPE_COUNT];
static inline int st_type_has_driver(st_type_t t) { return t == ST_IDE || t == ST_SATA || t == ST_SCSI || t == ST_NVME || t == ST_USB || t == ST_FD || t == ST_CD; }

/* result codes of st_parse_id() / st_resolve() */
#define ST_OK              0
#define ST_E_SYNTAX        1   /* not <type><digits> with at least device + 2-digit partition */
#define ST_E_UNKNOWN_TYPE  2
#define ST_E_NO_DRIVER     3   /* a known type this build has no driver for */
#define ST_E_NO_DEVICE     4
#define ST_E_NO_PARTITION  5
#define ST_E_EXTENDED      6   /* the partition is an MBR extended container: it holds partitions, it is not one */
#define ST_E_TOO_SMALL     7
#define ST_E_OVERLAP_BOOT  8   /* the target overlaps the installation that is running right now */
#define ST_E_RANGE         9   /* the partition table points outside the device */
#define ST_E_READ_ONLY    10   /* an optical disc: nothing can be written to it */

/* The size of one complete MiniWin installation (the fixed disk layout of fs.h: LBA 0..2047). */
#define ST_INSTALL_SECTORS 2880      /* MW_ROOTFS_LBA + MW_ROOTFS_STOCK_SECTORS (src/fs/mwfs/fs.h); build.sh checks they agree */

/* ================================================================ partitions */
typedef struct {
    int number;            /* 1-based, as in the storage id; 0 is never a partition (it means "whole device") */
    u32 start;             /* first absolute sector */
    u32 sectors;
    u8  type;              /* MBR partition type byte (0 for GPT entries) */
    int is_gpt;
    int active;            /* MBR "bootable" flag */
    int extended_container;/* MBR extended partition: contains logical partitions, is not itself installable */
} st_part_t;

#define ST_SCHEME_NONE 0   /* no valid partition table (blank, or a table-less volume) */
#define ST_SCHEME_MBR  1
#define ST_SCHEME_GPT  2

#define ST_MAX_PART_NUMBER 99
#define ST_MAX_LOGICAL     32   /* logical-partition chain walk limit (a corrupt or cyclic chain must still end) */

static inline u32 st_le32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }

static inline int st_is_extended_type(u8 t) { return t == 0x05 || t == 0x0F || t == 0x85; }

/* One 16-byte MBR entry -> st_part_t. Returns 0 for an empty entry. */
static inline int st_mbr_entry(const u8 *e, int number, st_part_t *out) {
    u8 type = e[4];
    u32 start = st_le32(e + 8), count = st_le32(e + 12);
    if (type == 0 || count == 0) return 0;
    out->number = number; out->start = start; out->sectors = count; out->type = type;
    out->is_gpt = 0; out->active = (e[0] == 0x80); out->extended_container = st_is_extended_type(type);
    return 1;
}

static inline int st_read(int pos, u32 lba, u8 *buf) {
    for (int i = 0; i < 512; i++) buf[i] = 0;
    return blk_read(pos, lba, buf);
}

/* Which partitioning scheme does the device carry? */
int st_scheme(int pos);

/* Fills `out` with partition `number` of the device at `pos`. Returns 1 if it exists. */
int st_get_partition(int pos, int number, st_part_t *out);

/* Lists the device's partitions in number order. Returns how many were stored (at most `max`). */
int st_list_partitions(int pos, st_part_t *out, int max);

/* ================================================================ storage ids */
typedef struct { st_type_t type; u32 dev; u32 part; } st_id_t;

static inline int st_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

/* Syntax only: "<type><dev digits><2 partition digits>". Case-insensitive. */
int st_parse_id(const char *s, st_id_t *out);

/* Writes the canonical id ("sata103") into out (>= 16 bytes). */
static inline void st_format_id(st_type_t type, u32 dev, u32 part, char *out) {
    int n = 0;
    for (const char *p = st_type_names[type]; *p; p++) out[n++] = *p;
    char tmp[12]; int tn = 0;
    do { tmp[tn++] = (char)('0' + dev % 10); dev /= 10; } while (dev && tn < 10);
    while (tn) out[n++] = tmp[--tn];
    out[n++] = (char)('0' + (part / 10) % 10);
    out[n++] = (char)('0' + part % 10);
    out[n] = 0;
}

/* What an id points at, once resolved. */
typedef struct {
    st_type_t type;
    u32 dev;               /* the device number from the id */
    u32 part;              /* the partition number from the id (0 = whole device) */
    int whole;
    int pos;               /* device index in st_devs[] (blk.h): 0..3 = ide positions, 4.. = sata disks */
    u32 base;              /* absolute first sector of the target region */
    u32 sectors;           /* its length */
    st_part_t partition;   /* valid when !whole */
    char id[16];
} st_target_t;

/* Do two sector ranges overlap? */
static inline int st_overlap(u32 a, u32 alen, u32 b, u32 blen) {
    return a < b + blen && b < a + alen;
}

/* Turns an id string into a concrete, SAFE target, or says why not (ST_E_*). Safe means: the device exists and the
 * region lies inside it, a partition is a real (non-container) partition, it is big enough for a complete
 * installation, and none of it overlaps the installation this kernel is running from. */
int st_resolve(const char *s, st_target_t *t);

const char *st_error_text(int e);

/* ================================================================ finding the boot device */
/* The installation fields os-inst patches into the boot sector (src/arch/i386/boot/boot.asm: INSTALL_FIELDS_OFF). */
#define ST_BOOT_FIELDS_OFF 432

/* The BIOS loaded this installation's boot sector to 0x7C00 and boot.asm leaves most of it alone (it only writes its own
 * disk-address packet, which sits between the first bytes of code and the install fields). The first ST_BOOT_CODE_BYTES
 * bytes (the code every MiniWin boot sector starts with) and everything from the install fields to the signature are
 * therefore still exactly what the disk holds -- a fingerprint of "the sector the machine really booted". */
#define ST_BOOT_CODE_BYTES 48
#ifndef MW_BOOTSECT_COPY                                   /* (host tests point this at a fake) */
#define MW_BOOTSECT_COPY ((const u8 *)(unsigned long)(MW_RAM_BASE + 0x7C00u))
#endif

static inline int st_boot_sector_matches(const u8 *disk_sector) {
    const u8 *mem = MW_BOOTSECT_COPY;
    for (int i = 0; i < ST_BOOT_CODE_BYTES; i++) if (disk_sector[i] != mem[i]) return 0;
    for (int i = ST_BOOT_FIELDS_OFF; i < 512; i++) if (disk_sector[i] != mem[i]) return 0;
    return 1;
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
extern u32 st_boot_id;
extern int st_boot_found;

void st_boot_locate(u32 base, u32 id);

#endif
