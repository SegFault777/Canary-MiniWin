/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef BLK_H
#define BLK_H
#include "arch/i386/mm/memmap.h"
#include "kernel/types.h"
#include "drivers/storage/ata.h"
#include "drivers/storage/ahci.h"
#include "drivers/storage/mpt.h"
#include "drivers/storage/nvme.h"
#include "drivers/storage/fdc.h"
#include "drivers/storage/atapi.h"
#include "drivers/bus/usb/msc.h"

/* blk.h -- "the disks": one numbered table of every block device the kernel can drive, whatever bus it sits on, and
 * the read/write that dispatches to the right driver. Above this file nothing cares whether a sector comes through
 * legacy IDE ports (ata.h), an AHCI SATA port (ahci.h) or, later, a SCSI controller: it asks for (device, absolute
 * LBA, 512 bytes).
 *
 * The device index (`d`, also called `pos` in st_target_t for historical reasons) is laid out by type:
 *      0..3    ide   -- by POSITION, always listed (ide1 = primary master ... ide4 = secondary slave)
 *      4..11   sata  -- in discovery order, controller by controller, port by port: sata1, sata2, ...
 *      12..19  scsi  -- LSI Logic / MPT controllers (mpt.h), controller by controller, target id by target id
 *      20..23  nvme  -- NVM Express SSDs (nvme.h), namespace 1 of each controller
 *      24      fd    -- the floppy the machine booted from (fdc.h), only when it did
 *      25..28  cd    -- ATAPI CD/DVD drives (atapi.h), by IDE POSITION like ide1..4: cd3 = the secondary master. Read-only.
 *      29..32  usb   -- USB mass storage (usb/msc.h), in the order the drives were plugged in: usb1, usb2, ... (xHCI, EHCI and OHCI)
 * and a storage id's device number is 1-based within its type ("sata2" = the second AHCI disk found).
 *
 * The BOOT device (blk_boot_dev) is the disk this installation runs from, and ata_read_sector()/ata_write_sector() --
 * the calls fs.h, the icon cache and the program slots have always used -- talk to it, relative to blk_boot_base (the
 * first sector of this installation: non-zero only when MiniWin lives inside a partition, see storage.h). */

typedef enum { ST_IDE = 0, ST_SATA, ST_NVME, ST_SCSI, ST_USB, ST_FD, ST_CD, ST_TYPE_COUNT } st_type_t;

#define BLK_IDE_FIRST   0
#define BLK_SATA_FIRST  (BLK_IDE_FIRST + ATA_POSITIONS)
#define BLK_SCSI_FIRST  (BLK_SATA_FIRST + AHCI_MAX_DEVS)
#define BLK_NVME_FIRST  (BLK_SCSI_FIRST + MPT_MAX_DEVS)
#define BLK_FD_FIRST    (BLK_NVME_FIRST + NVME_MAX_DEVS)
#define BLK_CD_FIRST    (BLK_FD_FIRST + FD_MAX_DEVS)
#define BLK_USB_FIRST   (BLK_CD_FIRST + ATA_POSITIONS)
#define BLK_DEV_MAX     (BLK_USB_FIRST + MSC_MAX_DEVS)

static inline int blk_type_of(int d) { return d < BLK_SATA_FIRST ? ST_IDE : d < BLK_SCSI_FIRST ? ST_SATA : d < BLK_NVME_FIRST ? ST_SCSI : d < BLK_FD_FIRST ? ST_NVME : d < BLK_CD_FIRST ? ST_FD : d < BLK_USB_FIRST ? ST_CD : ST_USB; }
static inline int blk_first_of(int type) { return type == ST_IDE ? BLK_IDE_FIRST : type == ST_SATA ? BLK_SATA_FIRST : type == ST_SCSI ? BLK_SCSI_FIRST : type == ST_NVME ? BLK_NVME_FIRST : type == ST_FD ? BLK_FD_FIRST : type == ST_CD ? BLK_CD_FIRST : type == ST_USB ? BLK_USB_FIRST : -1; }
static inline int blk_count_of(int type) { return type == ST_IDE ? ATA_POSITIONS : type == ST_SATA ? AHCI_MAX_DEVS : type == ST_SCSI ? MPT_MAX_DEVS : type == ST_NVME ? NVME_MAX_DEVS : type == ST_FD ? FD_MAX_DEVS : type == ST_CD ? ATA_POSITIONS : type == ST_USB ? MSC_MAX_DEVS : 0; }
/* storage id (type, 1-based device number) -> device index, or -1 when no such slot can exist */
static inline int blk_index(int type, u32 number) {
    if (number < 1 || number > (u32)blk_count_of(type)) return -1;
    return blk_first_of(type) + (int)number - 1;
}

typedef struct {
    int  present;
    u32  sectors;       /* usable (LBA28-addressable) sectors */
    char model[41];
} st_dev_t;
/* One slot more than there are real devices: index BLK_RAM_DEV (= BLK_DEV_MAX) is the RAM DISK of a live boot (live.h) -- the whole boot
 * image copied from the disc into memory. It exists only then, is the boot device then, and is the only device that is not on a bus. */
#define BLK_RAM_DEV BLK_DEV_MAX
extern st_dev_t st_devs[BLK_DEV_MAX + 1];
extern u8 *blk_ram;
extern u32 blk_ram_sectors;
extern int st_scanned;

/* Absolute-LBA sector I/O on device d. 1 = worked, 0 = failed (bad device, error, timeout). */
int blk_read(int d, u32 lba, void *buf);
int blk_write(int d, u32 lba, const void *buf);

/* Brings the bus drivers up (once) and fills st_devs[]. Cheap to repeat: IDE is re-identified, the other buses report
 * what their init found. pci_scan() must have run first. */
void st_scan(void);

/* ---- the BOOT device ---- */
extern int blk_boot_dev;
extern u32 blk_boot_base;

extern void (*blk_guard)(void);                        /* see blk.c */
static inline int ata_read_sector(u32 lba, void *buf) { return blk_read(blk_boot_dev, blk_boot_base + lba, buf); }
static inline int ata_write_sector(u32 lba, const void *buf) { return blk_write(blk_boot_dev, blk_boot_base + lba, buf); }

#endif
