/* SPDX-License-Identifier: GPL-3.0-only */
/* font.c -- the definitions of gfx/font/font.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "gfx/font/font.h"
#include "drivers/console/vga.h"
#include "font_latin_data.h"
#include "gfx/font/font_kern.h"
#include "gfx/font/font_ko.h"
#include "kernel/types.h"

/* 1.1-alpha-14: the font is no longer one fixed table. A FACE is a cell size plus a Latin table and a Hangul table whose glyphs are
 * `font_cell` rows of u16 (MSB-aligned, so a 7-pixel face just uses fewer columns). The three pointers below select the face in use;
 * they start on the built-in Galmuri11 (this file's tables and the inflated Hangul table), which is the only face the floppy image
 * carries. Everything that reads a glyph goes through font_latin_glyph() / ko_glyph_for_codepoint(), and everything that lays text out
 * uses FONT_CELL, so switching face is: set font_cell and the table pointers. (Galmuri7/9/14 and the Bold face come from the font pack
 * on the full image; see docs/dev.) */
int font_cell = 11;

int font_desc = FONT_LATIN_DESC;       /* rows of DESCENDER under each Latin glyph of the face in use: the tails of g j p q y , that do not fit the square cell */

const u16 *font_cur_latin = &font_latin[0][0];                       /* FONT_LATIN_COUNT glyphs of font_cell + font_desc rows */

void font_draw_char(int x, int y, char c, u32 color) {
    if (c < FONT_LATIN_FIRST_CP || c >= FONT_LATIN_FIRST_CP + FONT_LATIN_COUNT) {
        return; /* don't know this character, and not gonna guess */
    }
    const u16 *glyph = font_latin_glyph((int)(unsigned char)c - FONT_LATIN_FIRST_CP);

    /* the cell, then the descender rows under it (1.1-alpha-14: the tail of a "g" is no longer cut off at the cell's last row) */
    for (int row = 0; row < FONT_CELL + font_desc; row++) {
        u16 bits = glyph[row];
        if (!bits) continue;
        for (int col = 0; col < FONT_CELL; col++) {
            if (bits & (0x8000 >> col)) {
                bb_putpixel(x + col, y + row, color);
            }
        }
    }
}

/* ============================================================
 * KERNING (1.1-alpha-12) -- Settings > Text > Kerning.
 *
 * The font is a fixed 11x11 cell, so "AV" sits in two cells with a hole between the shoulders of the A and the V, and an "i" sits
 * in a cell three times as wide as it is. Kerning fixes both without a second font and without a table:
 *   - every glyph's INK (the first and last column that has a pixel in it) is measured straight from its bitmap, and the kerned
 *     advance is ink width + 1 empty column (never wider than the cell, so kerned text is never wider than fixed text);
 *   - for a pair of letters, each of the 11 pixel rows says how far the right edge of the first letter is from the left edge of the
 *     second; the tightest row decides how much the pair may slide together while keeping one empty column there. That is how A/V,
 *     T/o, L/T, P/A close up and how l/l or H/H do not move at all -- the same idea a type designer's kerning table encodes by
 *     hand, computed here from the pixels (11 clz/ctz per pair, nothing stored). A pair never moves more than KERN_MAX pixels.
 * Latin letters are kerned everywhere text is proportional: UI labels (ko_draw_mixed_string / ko_string_width), every text field
 * (ui/textfield.h), the Notepad text area, MiniShell's output (words kept on the column grid, see apps/terminal.h) and web page text
 * (layout.h/render.h through font_kern.h). Hangul syllables are full-cell squares and are never kerned.
 * `font_kerning` is the switch (Settings > Text); off, ko_draw_mixed_string is exactly what it was in alpha-11.
 * ============================================================ */
int font_kerning = 1;

/* how far to the right the NEXT character starts after `c` (kerned) */
int font_adv(char c) { return fkx_adv(fk_glyph(c), c, FONT_CELL); }

/* the extra shift (0 .. -KERN_MAX) between `a` and a following `b` */
int font_kern(char a, char b) { return fkx_kern(fk_glyph(a), fk_glyph(b), FONT_CELL); }

int font_width_k(const char *s) { return ko_string_width(s); }

void font_draw_k(int x, int y, const char *s, u32 color) { ko_draw_mixed_string(x, y, s, color); }

/* Rotates a glyph 90 degrees on the way to the screen, purely by
 * relabeling which bit goes where -- no actual spinning involved, we
 * just read the same 11x11 bitmap sideways. This is exactly the kind of
 * "vertical logo" trick Windows 95 pulled off in its Start Menu, and
 * we're stealing it shamelessly rather than shipping a whole second
 * font just so a handful of letters can stand up straight.
 * (x,y) is the top-left corner of the resulting FONT_CELLxFONT_CELL
 * box, same as font_draw_char -- it just happens to contain a sideways
 * letter. Uppercased first (via to_upper) since the vertical taskbar
 * strip is the one spot in the UI that still wants shouty caps. */
void font_draw_char_vertical(int x, int y, char c, u32 color) {
    char u = to_upper(c);
    if (u < FONT_LATIN_FIRST_CP || u >= FONT_LATIN_FIRST_CP + FONT_LATIN_COUNT) return;
    const u16 *glyph = font_latin_glyph((int)(unsigned char)u - FONT_LATIN_FIRST_CP);

    for (int row = 0; row < FONT_CELL; row++) {
        u16 bits = glyph[row];
        for (int col = 0; col < FONT_CELL; col++) {
            if (bits & (0x8000 >> col)) {
                bb_putpixel(x + row, y + (FONT_CELL - 1 - col), color);
            }
        }
    }
}

