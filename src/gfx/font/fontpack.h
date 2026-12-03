/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_FONTPACK_H
#define MW_FONTPACK_H
#include "kernel/types.h"

/* fontpack.h -- the FONT PACK reader (1.1-alpha-14).
 *
 * The Hangul table of the built-in face (Galmuri11) used to ride in the kernel image: 62,755 bytes of a kernel that has no room left
 * (it must fit the 512 KB the boot loader reads, below the real-mode ceiling). Now every face -- Galmuri11, the default, and on the full
 * image Galmuri7 / 9 / 14 and Galmuri11 Bold -- lives in the FONT PACK, a region of the system area of the disk image
 * (src/fs/mwfs/fs.h MW_FONT_LBA .. +MW_FONT_SECTORS; tools/gen_font_pack.py writes it, tools/install_fontpack.py puts it in an image).
 *
 * Pack: sector 0 = "MWFP", version, count, then 40-byte entries (name[16], cell, bold, desc, start sector, sectors, raw bytes, packed
 * bytes, crc32 of the raw bytes); each face is ONE LZ4 block (src/lib/lz/lz.h) of u16 rows, `cell` rows per Hangul glyph and `cell + desc` per Latin glyph (the tails of g j p q y , under the cell), in this order: the 11172
 * Hangul syllables, the 51 jamo, the 95 Latin glyphs U+0020..U+007E. (Syllables first so face 0 lands exactly where font8x8_ko has
 * always pointed: MW_KFONT_ADDR.)
 *
 * fontpack_boot() runs once, in kernel_boot(), after the heap exists and before the first frame: it loads face 0 into MW_KFONT_ADDR and
 * checks it against KO_FONT_CHECKSUM. The Latin and jamo tables of face 0 stay the built-in ones (font_latin_data.h, font_ko_data.h);
 * the other faces bring their own (font_cur_latin / font_cur_ko / font_cur_ko_jamo, see font.h). A pack that is missing or damaged
 * costs the Hangul glyphs (blank), nothing else -- the boot reports it on the serial port and goes on.
 * Needs: blk.h (ata_read_sector), lz.h, mm.h (kmalloc), mwfs.h (mwfs_crc32_update), font_ko_data.h, fs.h. */

#define FP_MAX      12
#define FP_ENT_OFF  12
#define FP_ENT_SZ   40

typedef struct {
    char name[16];
    u8   cell, bold;
    u16  desc;                    /* rows of descender under each Latin glyph (0 in a pack written before alpha-14's fix) */
    u32  start, sectors, raw, packed, crc;
} fp_entry_t;

extern fp_entry_t fp_ent[FP_MAX];
extern int        fp_n;

/* Reads face `i` and inflates it into dst (fp_ent[i].raw bytes); 1 only if the CRC of the result matches. */
int fp_load(int i, u8 *dst);

/* Boot: face 0 (Galmuri11, 11 rows) into MW_KFONT_ADDR. 1 = loaded and verified. */
int fontpack_boot(void);

#endif
