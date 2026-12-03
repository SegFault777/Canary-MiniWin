/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_TTF_H
#define MW_TTF_H
#include "kernel/types.h"

/* ttf.h -- a TrueType rasterizer for the Fonts folder (1.1-alpha-14).
 *
 * Reads a .ttf (or a TrueType-flavoured .otf, or the first font of a .ttc) that sits in memory and turns glyphs into the same 1-bit rows the
 * font pack carries: u16 per row, MSB-aligned, bit 15 = the leftmost pixel, the baseline on the last row of the `cell` square and the tails
 * of g j p q y under it (src/gfx/font/fontpack.h describes the face layout; ttf_make_face() below builds a whole face).
 *
 * What it does: sfnt table directory, head / maxp / loca / glyf / cmap (formats 4 and 12) / hhea, simple and composite glyphs (scale, x/y
 * scale and 2x2 matrices, x/y offsets), quadratic outlines flattened into line segments, non-zero winding fill with exact horizontal
 * coverage and TTF_SS sub-scanlines, then a coverage threshold. Everything is integer (26.6 fixed point); no 64-bit arithmetic, no libc.
 * What it does NOT do: hinting (so small sizes of ordinary fonts look soft -- pixel fonts such as Galmuri are exact, their outlines lie on
 * the pixel grid), CFF outlines (a .otf with PostScript outlines is refused with TTF_ERR_CFF), point-matching composites, variable fonts'
 * variations (the default instance is drawn), kerning, ligatures, vertical text.
 * Every read is bounds-checked: a damaged or hostile font costs its own glyphs (blank), never memory outside the file or the work area.
 * Needs: nothing but u8/u16/u32/i32 (host tests and the kernel both have them). */

#define TTF_OK          0
#define TTF_ERR_FORMAT  1                       /* not an sfnt font, or the table directory is damaged */
#define TTF_ERR_CFF     2                       /* OpenType with PostScript (CFF) outlines: not supported */
#define TTF_ERR_TABLES  3                       /* a table we need is missing or does not fit */
#define TTF_ERR_CMAP    4                       /* no Unicode character map we can read */

#define TTF_SS          4                       /* sub-scanlines per pixel row */
#define TTF_MAX_EDGES   3072
#define TTF_MAX_PTS     1200
#define TTF_MAX_CROSS   160
#define TTF_MAX_DEPTH   5
#define TTF_MAX_PARTS   64                      /* components in one composite glyph tree */
#define TTF_COV_MIN     (TTF_SS * 64 * 45 / 100)  /* a pixel is ink when at least 45% of it is covered */

typedef struct {
    const u8 *d; u32 n;
    u32 head, maxp, loca, loca_n, glyf, glyf_n, cmap, hhea;
    u32 upm; i32 asc, dsc; u32 nglyph; int loca_long;
    u32 sub4, sub12;                            /* absolute offsets of the cmap subtables we use (0 = none) */
} ttf_t;

typedef struct { i32 x0, y0, x1, y1; } ttf_edge_t;

/* The scratch space of one glyph: the caller allocates it once (about 60 KB) and reuses it for every glyph. */
typedef struct {
    ttf_edge_t e[TTF_MAX_EDGES]; int ne; int over;
    i32 px[TTF_MAX_PTS], py[TTF_MAX_PTS]; u8 on[TTF_MAX_PTS], fl[TTF_MAX_PTS];
    i32 ppem; int parts;
} ttf_work_t;

/* ---- bounds-checked reads (a read outside the file gives 0) ---- */
static inline u32 ttf_u8(const ttf_t *t, u32 o)  { return (o < t->n) ? t->d[o] : 0; }
static inline u32 ttf_u16(const ttf_t *t, u32 o) { return (o + 2 > o && o + 2 <= t->n) ? (u32)((t->d[o] << 8) | t->d[o + 1]) : 0; }
static inline i32 ttf_s16(const ttf_t *t, u32 o) { u32 v = ttf_u16(t, o); return (i32)(v & 0x8000u ? (i32)v - 65536 : (i32)v); }
static inline u32 ttf_u32(const ttf_t *t, u32 o) { return (o + 4 > o && o + 4 <= t->n) ? ((u32)t->d[o] << 24 | (u32)t->d[o + 1] << 16 | (u32)t->d[o + 2] << 8 | t->d[o + 3]) : 0; }

/* Opens a font held in memory. TTF_OK or one of the TTF_ERR_ codes; `t` is only usable after TTF_OK. */
int ttf_open(ttf_t *t, const u8 *data, u32 n);

/* font units -> 26.6 pixels, rounded to nearest (no 64-bit: |v| <= 2^18 and ppem <= 64 keep v * ppem * 64 inside 32 bits) */
static inline i32 ttf_px64(const ttf_work_t *w, i32 v, u32 upm) {
    i32 num = v * w->ppem * 64, h = (i32)(upm / 2);
    return num >= 0 ? (num + h) / (i32)upm : -((-num + h) / (i32)upm);
}

static inline i32 ttf_abs(i32 v) { return v < 0 ? -v : v; }
/* (a * x + b * y) >> 16 with a 64-bit intermediate: two widening 32x32 multiplies, which the compiler does inline (no libgcc call) */
static inline i32 ttf_mat(i32 a, i32 b, i32 x, i32 y) { return (i32)((((long long)a * x) + ((long long)b * y)) >> 16); }

/* ---- a whole face, in the font pack's layout (src/gfx/font/fontpack.h) ----
 * `out` receives (11172 + 51) * cell + 95 * (cell + desc) rows of u16; `ppem` is the em size in pixels.
 * `fallback` (or 0) is another face of the SAME cell and desc in that layout: the glyphs the font does not have (Hangul in a Latin-only font) are copied from it.
 * Returns the number of glyphs the font supplied in `got[0..2]` = syllables, jamo, Latin. */
#define TTF_SYLLABLES 11172
#define TTF_JAMO      51
#define TTF_LATIN     95
/* If set, ttf_make_face() calls it every 256 glyphs with (glyphs done, glyphs in all) -- a progress bar can hang on it. */
extern void (*ttf_progress)(u32 done, u32 total);
u32 ttf_face_rows(int cell, int desc);

void ttf_make_face(const ttf_t *t, ttf_work_t *w, int ppem, int cell, int desc, const u16 *fallback, u16 *out, u32 got[3]);

#endif
