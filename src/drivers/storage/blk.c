/* SPDX-License-Identifier: GPL-3.0-only */
/* blk.c -- the definitions of drivers/storage/blk.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/storage/blk.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/storage/ahci.h"
#include "drivers/storage/ata.h"
#include "drivers/storage/atapi.h"
#include "drivers/bus/usb/msc.h"
#include "drivers/storage/fdc.h"
#include "drivers/storage/mpt.h"
#include "drivers/storage/nvme.h"
#include "kernel/types.h"

st_dev_t st_devs[BLK_DEV_MAX + 1];

u8 *blk_ram = 0;            /* the RAM disk's memory (0 = not a live boot) */

u32 blk_ram_sectors = 0;

int st_scanned = 0;

/* Called before any sector of a real or RAM disk moves (1.1-alpha-15-ac: a program preempted in the middle of a file call is finished first). 0 = nobody. */
void (*blk_guard)(void) = 0;

/* Absolute-LBA sector I/O on device d. 1 = worked, 0 = failed (bad device, error, timeout). */
int blk_read(int d, u32 lba, void *buf) {
    if (blk_guard) blk_guard();
    if (d == BLK_RAM_DEV) {
        if (!blk_ram || lba >= blk_ram_sectors) return 0;
        const u32 *src = (const u32 *)(blk_ram + (u32)lba * 512u); u32 *dst = (u32 *)buf;
        for (int i = 0; i < 128; i++) dst[i] = src[i];
        return 1;
    }
    if (d < 0 || d >= BLK_DEV_MAX) return 0;
    if (d < BLK_SATA_FIRST) return ata_at_read(ata_positions[d].io, ata_positions[d].slave, lba, buf);
    if (d < BLK_SCSI_FIRST) return ahci_read(d - BLK_SATA_FIRST, lba, buf);
    if (d < BLK_NVME_FIRST) return mpt_read(d - BLK_SCSI_FIRST, lba, buf);
    if (d < BLK_FD_FIRST) return nvme_read(d - BLK_NVME_FIRST, lba, buf);
    if (d < BLK_CD_FIRST) return fd_read(d - BLK_FD_FIRST, lba, buf);
    if (d < BLK_USB_FIRST) return atapi_read(d - BLK_CD_FIRST, lba, buf);
    return msc_read(d - BLK_USB_FIRST, lba, buf);
}

int blk_write(int d, u32 lba, const void *buf) {
    if (blk_guard) blk_guard();
    if (d == BLK_RAM_DEV) {                                   /* the live system's disk: RAM, so writing works -- until the next reboot */
        if (!blk_ram || lba >= blk_ram_sectors) return 0;
        const u32 *src = (const u32 *)buf; u32 *dst = (u32 *)(blk_ram + (u32)lba * 512u);
        for (int i = 0; i < 128; i++) dst[i] = src[i];
        return 1;
    }
    if (d < 0 || d >= BLK_DEV_MAX) return 0;
    if (d < BLK_SATA_FIRST) return ata_at_write(ata_positions[d].io, ata_positions[d].slave, lba, buf);
    if (d < BLK_SCSI_FIRST) return ahci_write(d - BLK_SATA_FIRST, lba, buf);
    if (d < BLK_NVME_FIRST) return mpt_write(d - BLK_SCSI_FIRST, lba, buf);
    if (d < BLK_FD_FIRST) return nvme_write(d - BLK_NVME_FIRST, lba, buf);
    if (d < BLK_CD_FIRST) return fd_write(d - BLK_FD_FIRST, lba, buf);
    if (d < BLK_USB_FIRST) return 0;                          /* optical discs are read-only */
    return msc_write(d - BLK_USB_FIRST, lba, buf);
}

/* Brings the bus drivers up (once) and fills st_devs[]. Cheap to repeat: IDE is re-identified, the other buses report
 * what their init found. pci_scan() must have run first. */
void st_scan(void) {
    ahci_init();
    mpt_init();
    nvme_init();
    fd_init();
    for (int i = 0; i < BLK_DEV_MAX; i++) { st_devs[i].present = 0; st_devs[i].sectors = 0; st_devs[i].model[0] = 0; }
    int is_disk[ATA_POSITIONS] = { 0, 0, 0, 0 };
    for (int i = 0; i < ATA_POSITIONS; i++) {
        ata_ident_t id;
        if (ata_at_identify(&ata_positions[i], &id)) {
            is_disk[i] = 1;
            st_devs[i].present = 1;
            st_devs[i].sectors = id.sectors;
            for (int k = 0; k < 41; k++) st_devs[i].model[k] = id.model[k];
        }
    }
    atapi_init(is_disk);                                      /* optical drives at the positions that hold no disk (once) */
    for (int i = 0; i < ATA_POSITIONS; i++) if (atapi_devs[i].present) {
        st_dev_t *s = &st_devs[BLK_CD_FIRST + i];
        s->present = 1; s->sectors = atapi_devs[i].sectors;
        for (int k = 0; k < 41; k++) s->model[k] = atapi_devs[i].model[k];
    }
    for (int i = 0; i < ahci_dev_count; i++) {
        st_dev_t *s = &st_devs[BLK_SATA_FIRST + i];
        s->present = 1; s->sectors = ahci_devs[i].sectors;
        for (int k = 0; k < 41; k++) s->model[k] = ahci_devs[i].model[k];
    }
    for (int i = 0; i < mpt_dev_count; i++) {
        st_dev_t *s = &st_devs[BLK_SCSI_FIRST + i];
        s->present = 1; s->sectors = mpt_devs[i].sectors;
        for (int k = 0; k < 41; k++) s->model[k] = mpt_devs[i].model[k];
    }
    for (int i = 0; i < nvme_dev_count; i++) {
        st_dev_t *s = &st_devs[BLK_NVME_FIRST + i];
        s->present = 1; s->sectors = nvme_devs[i].sectors;
        for (int k = 0; k < 41; k++) s->model[k] = nvme_devs[i].model[k];
    }
    for (int i = 0; i < MSC_MAX_DEVS; i++) if (msc_devs[i].present) {           /* USB drives: whatever usb_init()/the hot-plug poll attached so far */
        st_dev_t *s = &st_devs[BLK_USB_FIRST + i];
        s->present = 1; s->sectors = msc_devs[i].sectors;
        for (int k = 0; k < 41; k++) s->model[k] = msc_devs[i].model[k];
    }
    if (fd_dev_count) {
        st_dev_t *s = &st_devs[BLK_FD_FIRST];
        static const char fm[] = "3.5in 1.44MB floppy";
        s->present = 1; s->sectors = FD_SECTORS;
        for (int k = 0; k < (int)sizeof fm; k++) s->model[k] = fm[k];
    }
    st_scanned = 1;
}

/* ---- the BOOT device ---- */
int blk_boot_dev = 0;       /* index into st_devs[]: the device this installation runs from (default ide1) */

u32 blk_boot_base = 0;      /* first sector of this installation on that device (0 = it owns the disk) */

