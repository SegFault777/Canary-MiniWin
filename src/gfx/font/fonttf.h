/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_FONTTF_H
#define MW_FONTTF_H
#include "fs/vfs/vfs.h"
#include "kernel/types.h"

/* fonttf.h -- the TrueType fonts the user has installed (1.1-alpha-14): a short list, and the building of a face out of one.
 *
 * "Installing" a font (Control Panel > Font > Install New Font) copies the .ttf into /lib/fonts and adds it to this list; the list is rebuilt from
 * /lib/fonts whenever the Fonts folder opens, so what was copied survives a restart on an installed disk. A font installed without the copy
 * (the check box off) is listed by its path only, for this session. The list is also where the face's SIZE lives: the cell a font is drawn at.
 *
 * A face is made when it is needed -- to be looked at or to become the system font -- by ttf.h: the .ttf is read into the heap, every Hangul
 * syllable, jamo and Latin glyph is rasterized at the cell size (ppem = cell + 1, like Galmuri), and what the font lacks (Hangul in a Latin-only
 * font) is taken from the Galmuri face of the same size, which is why only the sizes of the pack's regular faces (7, 9, 11, 14) are offered. The result is a heap block in the font
 * pack's layout, so fontface.h treats it like any other face. It takes a moment (about 11,300 glyphs); nothing is cached on disk.
 *
 * KEEPING one as the system font across a restart: the boot sector's byte 440 (setting_display.h) holds a pack index + 1 in bits 2-4, and the value 7
 * there means "a TrueType font": which one, and at what size, is the little text file /etc/FONT.CFG (the font's path, a new line, the size). Only a
 * font that lives in /lib/fonts can be kept -- a font used from another disk may not be there at boot. At boot the face is built again (about 11,300
 * glyphs, with a progress bar); if that fails (the file is gone, no memory) the default face stays.
 * Needs ttf.h, fontpack.h, font.h, font_ko.h, vfs.h, mm.h. */

#define UFT_MAX       8
#define UFT_DIR       "/lib/fonts"
#define UFT_FILE_MAX  (16u << 20)
#define UFT_CFG       "/etc/FONT.CFG"
#define UFT_PREF      7                                /* the value of bits 2-4 of the boot byte that means "the TrueType font of UFT_CFG" */

typedef struct { char name[24]; char path[VFS_PATH_MAX]; u8 cell; } uft_ent_t;
extern uft_ent_t uft_ent[UFT_MAX];
extern int uft_n;

/* The descender rows of a TrueType face at `cell` (that of the Galmuri face of the same size), or -1 if that size is not offered. */
int uft_desc_of(int cell);
/* The next offered size after `cell`: 7, 9, 11, 14, and round again. */
int uft_next_cell(int cell);

/* "NAME.TTF" / ".otf" / ".ttc" (any case)? */
int uft_is_font_name(const char *n);
/* The name without its extension, at most 23 characters. */
void uft_base(const char *file, char *out);

/* Lists a font (new, or with a fresh path); the index, or -1 when the list is full. */
int uft_add(const char *name, const char *path);

/* Lists every font file in /lib/fonts that is not listed yet. */
void uft_scan(void);

/* A whole file into the heap (0 if it is missing, empty, too big or unreadable); *n = its size. */
u8 *uft_read(const char *path, u32 *n);

/* The face of listed font k at its size, a heap block in the pack's layout; 0 if the file is gone or damaged or there is no memory. */
u8 *uft_build(int k);

/* Remembers listed font k (with its size) as the system font of the next boots. 1 = written; 0 = it cannot be kept (the font is not in /lib/fonts, or the write failed). */
int uft_save_cfg(int k);
/* At boot: lists /lib/fonts, reads UFT_CFG and returns the index of the font it names (its size set), or -1. */
int uft_load_cfg(void);

#endif
