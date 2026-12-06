/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef USB_MSC_H
#define USB_MSC_H
#include "kernel/types.h"
#include "drivers/bus/usb/usb.h"

/* usb/msc.h -- USB mass storage (flash drives, card readers, USB disks): the Bulk-Only Transport (BOT) class driver, 1.1-alpha-15.
 *
 * A device is a mass storage device when one of its interfaces has class 8 (mass storage), subclass 6 (the SCSI transparent command set)
 * and protocol 0x50 (Bulk-Only). It has a bulk-OUT and a bulk-IN endpoint, and every operation is the same three steps:
 *      bulk OUT   a 31-byte Command Block Wrapper ("USBC", a tag, the length and direction of the data, the SCSI command),
 *      bulk IN/OUT the data (if any),
 *      bulk IN    a 13-byte Command Status Wrapper ("USBS", the same tag, 0 = passed, 1 = failed, 2 = phase error).
 * The SCSI commands used are INQUIRY, TEST UNIT READY, REQUEST SENSE, READ CAPACITY(10), READ(10) and WRITE(10). Only 512-byte sectors are
 * supported (a device with another block size is logged and skipped), and no more than 2 TB (the 32-bit LBA of READ CAPACITY(10)).
 * A failed transfer is recovered the way the specification says: clear the stalled endpoint, and after a phase error or a lost wrapper the
 * Bulk-Only Mass Storage Reset followed by clearing both endpoints.
 *
 * The transfers themselves are the host controller's (usb_bulk() in usb.h): xHCI and EHCI implement them (OHCI not yet). This file sits ABOVE them
 * and below drivers/storage/blk.h, which gives every drive an index (usb1, usb2, ...) like the other buses. Everything goes through ONE
 * page-aligned bounce buffer (usb_mbuf), and a read fetches the 8-sector window around the sector asked for and keeps it there as its cache
 * (a 4 KB read costs three transfers, like a 512-byte one), so the next seven sectors are free; any other command drops the cache. */

#define MSC_MAX_DEVS 4

typedef struct {
    u8   present;
    u8   dev;               /* index into usb_devs[] */
    u32  sectors;           /* 512-byte sectors */
    char model[41];         /* "vendor product", as INQUIRY gave it */
} msc_dev_t;

extern msc_dev_t msc_devs[MSC_MAX_DEVS];

/* The enumerator calls these: `d` is configured and has its bulk endpoints set up (bin, bout, bmps, iface). msc_attach() asks the device what
 * it is and how big it is; 1 = a usable disk now sits in msc_devs[], 0 = it is not (and nothing is left behind). */
int  msc_attach(usb_dev_t *d);
void msc_detach(usb_dev_t *d);

/* One 512-byte sector of drive `idx` (0..MSC_MAX_DEVS-1): 1 = worked, 0 = no such drive, out of range, or the transfer failed. */
int  msc_read(int idx, u32 lba, void *buf);
int  msc_write(int idx, u32 lba, const void *buf);

#endif
