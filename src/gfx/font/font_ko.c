/* SPDX-License-Identifier: GPL-3.0-only */
/* font_ko.c -- the definitions of gfx/font/font_ko.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "gfx/font/font_ko.h"
#include "arch/i386/cpu/io.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/console/vga.h"
#include "font_ko_data.h"
#include "gfx/font/font.h"
#include "kernel/types.h"

/* The Hangul tables of the face in use: KO_SYLLABLE_COUNT, then KO_JAMO_COUNT, glyphs of font_cell rows each (the built-in Galmuri11
 * ones to begin with; see font.h). */
const u16 *font_cur_ko      = &font8x8_ko[0][0];

const u16 *font_cur_ko_jamo = &font8x8_ko_jamo[0][0];

void ko_font_draw_glyph(int x, int y, const u16 *glyph, u32 color) {
    if (!glyph) {
        /* We got asked to draw a codepoint we've never heard of. Rather
         * than silently drawing nothing (which just looks like a bug
         * someone will spend an hour chasing), slap down an obvious
         * little hollow box so it screams "something's missing here." */
        bb_rect(x, y, FONT_CELL - 1, FONT_CELL - 1, color);
        return;
    }
    for (int row = 0; row < FONT_CELL; row++) {
        u16 bits = glyph[row];
        for (int col = 0; col < FONT_CELL; col++) {
            if (bits & (0x8000 >> col)) {
                bb_putpixel(x + col, y + row, color);
            }
        }
    }
}

/* ============================================================
 * Mixed-string drawing -- for any UI text that's plain ASCII except for
 * our 3-byte-UTF-8 Hangul syllables/jamo sprinkled in (which is exactly
 * what SETTING.MWP's language switch produces: the same status bar,
 * menus, and dialogs, just occasionally speaking Korean instead of
 * English). This is the identical byte-sniffing loop the Notepad text
 * area already runs over whatever the user typed, just factored out so
 * a single-line UI label can use it too without hand-rolling the loop
 * again at every call site. No line-wrapping here on purpose -- UI
 * labels are short and single-line; that's Notepad's problem, not ours.
 * ============================================================ */
void ko_draw_mixed_string(int x, int y, const char *s, u32 color) {
    int cx = x;
    u32 len = 0;
    while (s[len]) len++; /* freestanding kernel, no strlen() lying around */
    u32 i = 0;
    while (i < len) {
        if (s[i] == '\n') { cx = x; y += FONT_LINE_H; i++; continue; }
        int clen = ko_utf8_char_len((unsigned char)s[i]);
        if (clen == 3 && i + 3 <= len) {
            ko_font_draw_codepoint(cx, y, ko_utf8_decode3(&s[i]), color);
            cx += FONT_CELL;
            i += 3;
        } else if (font_kerning) {                                 /* kerned Latin: ink-to-ink spacing, pairs tucked together */
            font_draw_char_k(cx, y, s[i], color);
            cx += font_adv(s[i]) + ((i + 1 < len && ko_utf8_char_len((unsigned char)s[i + 1]) == 1) ? font_kern(s[i], s[i + 1]) : 0);
            i += 1;
        } else {
            font_draw_char(cx, y, s[i], color);
            cx += FONT_CELL;
            i += 1;
        }
    }
}

/* Pixel width ko_draw_mixed_string() would take up -- every character,
 * English or Hangul, is one FONT_CELL-wide cell, so this is just a cell
 * count times FONT_CELL. Handy for centering a label (Yes/No buttons,
 * say) without caring which language is currently active. */
int ko_string_width(const char *s) {
    u32 len = 0;
    while (s[len]) len++;
    u32 i = 0;
    int w = 0;
    while (i < len) {
        int clen = ko_utf8_char_len((unsigned char)s[i]);
        if (clen == 3 && i + 3 <= len) { w += FONT_CELL; i += 3; continue; }
        if (font_kerning) w += font_adv(s[i]) + ((i + 1 < len && ko_utf8_char_len((unsigned char)s[i + 1]) == 1) ? font_kern(s[i], s[i + 1]) : 0);
        else w += FONT_CELL;
        i += 1;
    }
    return w;
}

/* Standalone compatibility-jamo codepoints (U+3131 block) for each of the
 * 19 initial-consonant slots. Fair warning: this is NOT just
 * KO_JAMO_BASE+i, because whoever designed this Unicode block decided to
 * interleave the 10 complex batchim (ㄳㄵㄶㄺㄻㄼㄽㄾㄿㅄ) right in the
 * middle of the 19 simple consonants instead of putting them somewhere
 * sane. So every value here is spelled out by hand instead of computed,
 * because trusting a pattern that isn't actually there is how bugs are
 * born. */
const int ko_jamo_cp_for_initial[19] = {
    0x3131,0x3132,0x3134,0x3137,0x3138,0x3139,0x3141,0x3142,0x3143,
    0x3145,0x3146,0x3147,0x3148,0x3149,0x314A,0x314B,0x314C,0x314D,0x314E,
};

/* Standalone compatibility-jamo codepoints for the 21 medial-vowel
 * slots. This chunk of the block is actually contiguous (unlike the
 * consonants above), but we're still spelling it out explicitly to match
 * style and so nobody has to trust an assumption at 2am. */
static const int ko_jamo_cp_for_medial[21] = {
    0x314F,0x3150,0x3151,0x3152,0x3153,0x3154,0x3155,0x3156,0x3157,
    0x3158,0x3159,0x315A,0x315B,0x315C,0x315D,0x315E,0x315F,0x3160,
    0x3161,0x3162,0x3163,
};

