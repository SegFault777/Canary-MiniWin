/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_LIVE_H
#define MW_LIVE_H
#include "drivers/storage/blk.h"
#include "kernel/types.h"

/* live.h -- the LIVE DISC (1.1-alpha-13): MiniWin run from the .iso, without touching any disk.
 *
 * THE PROBLEM. A CD boots through El Torito: the BIOS finds a "boot image" on the disc and presents it to the boot loader as an
 * ordinary hard disk (that is how the loader, which reads by INT 13h, gets stage 2 and the kernel into memory unchanged). But that
 * disk exists only inside the BIOS. The moment the kernel switches to protected mode, only the REAL devices on the buses it has drivers
 * for are visible -- the disc in the CD drive (atapi.h), not the disk image the BIOS showed -- so st_boot_locate() finds no device
 * that carries our boot sector, and the root volume (icons, programs, documents) has nowhere to be read from.
 *
 * THE FIX. The disc is there, as cd1..cd4, and an El Torito disc says WHERE its boot image is. So:
 *   1. tools/mkiso.py stamps the image's first sector with "LIVE" and the image's size (src/arch/i386/boot/boot.asm's live fields) in the disc's
 *      copy only, and builds the ISO (El Torito, hard-disk emulation, 5 MB at the very most).
 *   2. Here: if the sector the BIOS put at 0x7C00 carries that stamp, read each optical drive's El Torito boot catalog (volume
 *      descriptor 17 -> catalog -> the default entry's load address), check that the image's first sector IS our boot sector, then COPY
 *      THE WHOLE IMAGE into RAM and make that RAM the boot device (blk.h BLK_RAM_DEV, base 0). From there on everything -- icons,
 *      programs, /docs, the root volume -- works exactly as from a disk, and WRITES work too: they go to RAM and are gone at the next
 *      reboot (a live disc is a live disc). The installer (apps/installer.h) copies from that RAM image onto a real disk.
 * A disc is read 2048 bytes at a time; atapi.h serves it as four 512-byte sectors, so the arithmetic below is blocks * 4. */

#define LIVE_MAGIC        0x4556494Cu        /* 'L','I','V','E' read as a little-endian u32 */
#define LIVE_FIELD_OFF    (ST_BOOT_FIELDS_OFF - 8)
#define LIVE_MAX_SECTORS  10240u             /* 5 MB: the size the ISO may never exceed */
extern int live_boot;

static inline int live_read_block(int d, u32 block, u8 *out) {       /* one 2048-byte disc block as four 512-byte sectors */
    for (int i = 0; i < 4; i++) if (!blk_read(d, block * 4u + (u32)i, out + i * 512)) return 0;
    return 1;
}

/* Called once at boot, after the heap exists, when no device on any bus carried our boot sector. 1 = this is now a live boot. */
int live_try(void);

#endif
