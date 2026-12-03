/* SPDX-License-Identifier: GPL-3.0-only */
/* fontpack.c -- the definitions of gfx/font/fontpack.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "gfx/font/fontpack.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/storage/blk.h"
#include "font_ko_data.h"
#include "fs/mwfs/fs.h"
#include "fs/mwfs/mwfs.h"
#include "kernel/types.h"
#include "lib/lz/lz.h"
#include "mm/heap/mm.h"

fp_entry_t fp_ent[FP_MAX];

int        fp_n = 0;

/* Reads the pack's header sector; 0 if there is no valid pack. Fills fp_ent[0..fp_n). */
static int fp_scan(void) {
    u8 hdr[512];
    fp_n = 0;
    if (!ata_read_sector(MW_FONT_LBA, hdr)) return 0;
    if (hdr[0] != 'M' || hdr[1] != 'W' || hdr[2] != 'F' || hdr[3] != 'P') return 0;
    u32 ver = *(u32 *)(hdr + 4), n = *(u32 *)(hdr + 8);
    if (ver != 1 || n == 0 || n > FP_MAX) return 0;
    for (u32 i = 0; i < n; i++) {
        const u8 *src = hdr + FP_ENT_OFF + i * FP_ENT_SZ;
        u8 *dst = (u8 *)&fp_ent[i];
        for (u32 k = 0; k < FP_ENT_SZ; k++) dst[k] = src[k];
        fp_entry_t *e = &fp_ent[i];
        /* every number is checked before it is used: a damaged header must not make us read or write somewhere else */
        if (e->cell < 6 || e->cell > 16 || e->start < 1 || e->sectors == 0 || e->start + e->sectors > MW_FONT_SECTORS) return 0;
        if (e->desc > 4 || e->raw != ((u32)(KO_SYLLABLE_COUNT + KO_JAMO_COUNT) * e->cell + 95u * (e->cell + e->desc)) * 2u || e->packed > e->sectors * 512u) return 0;
    }
    fp_n = (int)n;
    return 1;
}

/* Reads face `i` and inflates it into dst (fp_ent[i].raw bytes); 1 only if the CRC of the result matches. */
int fp_load(int i, u8 *dst) {
    fp_entry_t *e = &fp_ent[i];
    u8 *packed = (u8 *)kmalloc(e->sectors * 512u);
    if (!packed) return 0;
    int ok = 1;
    for (u32 s = 0; s < e->sectors && ok; s++) ok = ata_read_sector(MW_FONT_LBA + e->start + s, packed + s * 512u);
    if (ok) ok = lz4_block_decode(packed, e->packed, dst, e->raw) == e->raw;
    kfree(packed);
    if (!ok) return 0;
    return ~mwfs_crc32_update(0xFFFFFFFFu, dst, e->raw) == e->crc;
}

/* Boot: face 0 (Galmuri11, 11 rows) into MW_KFONT_ADDR. 1 = loaded and verified. */
int fontpack_boot(void) {
    if (!fp_scan()) return 0;
    if (fp_ent[0].cell != 11 || fp_ent[0].bold) return 0;
    u8 *dst = (u8 *)MW_KFONT_ADDR;
    if (!fp_load(0, dst)) return 0;
    u32 h = 0x811C9DC5u;                                             /* the syllable table must be exactly the one the build was made with */
    for (u32 i = 0; i < KO_FONT_RAW_BYTES; i++) h = (h ^ dst[i]) * 0x01000193u;
    return h == KO_FONT_CHECKSUM;
}

