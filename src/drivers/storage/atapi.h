/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ATAPI_H
#define ATAPI_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "drivers/serial/serial.h"
#include "drivers/storage/ata.h"
#include "arch/i386/cpu/delay.h"

/* atapi.h -- CD-ROM / DVD drives on the legacy IDE channels (ATAPI: SCSI commands carried in 12-byte "packets" over the ATA
 * registers). It is what QEMU's `-cdrom`, VMware's and VirtualBox's "IDE CD/DVD" and every PC with an IDE optical drive present.
 *
 * What it is: a READ-ONLY block device, polled (PIO), at the same four positions as ide1..ide4 -- `cd3` is the ATAPI drive at the
 * secondary master, just as `ide3` would be a disk there. A disc has 2048-byte sectors; the storage layer speaks 512, so one disc
 * sector is served as four, with the last one read kept in a one-block cache (sequential 512-byte reads cost one drive access
 * per four). A drive with no disc, or a disc that will not become ready, is not listed. What it is not: a filesystem (ISO 9660 is a
 * later layer), audio, writing, booting from the disc (El Torito), SATA optical drives (those sit behind AHCI and are skipped there). */

#define ATAPI_BLOCK 2048u
typedef struct { int present; u32 sectors; char model[41]; } atapi_dev_t;     /* sectors in 512-byte units */
extern atapi_dev_t atapi_devs[ATA_POSITIONS];

#define atapi_cache ((u8 *)MW_BSSX_ATAPI)                    /* ATAPI_BLOCK bytes, evicted from .bss (memmap.h); kernel.c zeroes the block before boot */

/* Reads one 512-byte sector (absolute `lba`, 512-byte units) of the disc in position i. */
int atapi_read(int i, u32 lba, void *buf);

/* Finds the optical drives once (the caller has already identified the plain disks: positions with a disk are skipped). */
void atapi_init(const int *is_disk);

#endif
