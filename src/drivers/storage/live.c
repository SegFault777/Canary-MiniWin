/* SPDX-License-Identifier: GPL-3.0-only */
/* live.c -- the definitions of drivers/storage/live.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/storage/live.h"
#include "arch/i386/cpu/io.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/serial/serial.h"
#include "drivers/storage/ahci.h"
#include "drivers/storage/ata.h"
#include "drivers/storage/blk.h"
#include "drivers/storage/fdc.h"
#include "drivers/storage/mpt.h"
#include "drivers/storage/nvme.h"
#include "drivers/storage/storage.h"
#include "kernel/types.h"
#include "mm/heap/mm.h"

int live_boot = 0;                    /* 1: this boot runs from a RAM copy of the disc's image (the installer shows up only then) */

/* The El Torito boot image of the disc in optical drive `d`: its first 2048-byte block, or 0 when there is none. */
static u32 live_find_image(int d) {
    u8 *blk = (u8 *)MW_BSSX_LIVEBLK;                                 /* 2048 bytes, evicted from .bss (memmap.h) */
    if (!live_read_block(d, 17, blk)) return 0;                      /* the Boot Record Volume Descriptor is always block 17 */
    static const char sig[] = "EL TORITO SPECIFICATION";
    if (blk[0] != 0 || blk[1] != 'C' || blk[2] != 'D' || blk[3] != '0' || blk[4] != '0' || blk[5] != '1') return 0;
    for (int i = 0; sig[i]; i++) if (blk[7 + i] != (u8)sig[i]) return 0;
    u32 cat = st_le32(blk + 0x47);
    if (!live_read_block(d, cat, blk)) return 0;
    if (blk[0] != 1 || blk[30] != 0x55 || blk[31] != 0xAA) return 0;  /* the validation entry */
    if (blk[32] != 0x88) return 0;                                    /* the default entry must be bootable */
    return st_le32(blk + 32 + 8);                                     /* its load RBA: the image's first block */
}

/* Called once at boot, after the heap exists, when no device on any bus carried our boot sector. 1 = this is now a live boot. */
int live_try(void) {
    const u8 *mem = MW_BOOTSECT_COPY;
    u32 magic = st_le32(mem + LIVE_FIELD_OFF), sectors = st_le32(mem + LIVE_FIELD_OFF + 4);
    if (magic != LIVE_MAGIC || sectors < 2048u || sectors > LIVE_MAX_SECTORS) return 0;    /* not stamped as a live image */
    for (int d = BLK_CD_FIRST; d < BLK_USB_FIRST; d++) {
        if (!st_devs[d].present) continue;
        u32 image = live_find_image(d);
        if (!image) continue;
        u8 first[512];
        if (!blk_read(d, image * 4u, first) || !st_boot_sector_matches(first)) continue;   /* some other bootable disc */
        u8 *ram = (u8 *)kzalloc(sectors * 512u);
        if (!ram) { serial_puts("[LIVE] not enough memory for the disc image\n"); return 0; }
        serial_puts("[LIVE] copying the disc image into RAM\n");
        for (u32 s = 0; s < sectors; s++) {
            if (!blk_read(d, image * 4u + s, ram + s * 512u)) { serial_puts("[LIVE] read error\n"); kfree(ram); return 0; }
        }
        blk_ram = ram; blk_ram_sectors = sectors;
        st_dev_t *r = &st_devs[BLK_RAM_DEV];
        r->present = 1; r->sectors = sectors;
        const char *m = "RAM disk (live disc)"; int k = 0;
        for (; m[k]; k++) r->model[k] = m[k];
        r->model[k] = 0;
        blk_boot_dev = BLK_RAM_DEV; blk_boot_base = 0; st_boot_id = 0; st_boot_found = 1;
        live_boot = 1;
        serial_puts("[LIVE] running from RAM\n");
        return 1;
    }
    serial_puts("[LIVE] stamped as a live image, but no disc carries it\n");
    return 0;
}

