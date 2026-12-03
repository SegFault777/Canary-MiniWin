/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_IMG_H
#define MW_IMG_H
#include "kernel/types.h"

/* img.h -- picture decoders for MiniWeb: PNG (all colour types and depths, Adam7 included), JPEG (baseline / extended sequential
 * Huffman; progressive is not decoded) and GIF (first frame), plus the base64 + data: URI plumbing that feeds <img src="data:...">.
 *
 * Every decoder turns its input into one W*H array of 0x00RRGGBB pixels. Transparency is flattened onto white right here,
 * because the page canvas is white nine times out of ten and a painter that blends per pixel would cost more than it is worth.
 * No libc, no floating point (the kernel does not touch the FPU): inflate is the puff.c algorithm, the JPEG IDCT is
 * fixed-point. Memory comes from IMG_ALLOC / IMG_FREE (kmalloc / kfree in the kernel, malloc / free in the host tests).
 *
 * Nothing in here knows about the DOM; render.h / layout.h call img_for_src() and read the finished picture. */

#ifndef IMG_ALLOC
void *kmalloc(u32 n);                        /* mm/heap/mm.h */
int kfree(void *p);
#define IMG_ALLOC(n) kmalloc(n)
#define IMG_FREE(p)  kfree(p)
#endif

#define IMG_MAX_PIXELS (1600u * 1200u)       /* ~7.5MB of pixels: bigger pictures are not decoded (alt text is shown instead) */
#define IMG_MAX_RAW    (12u * 1024u * 1024u)

typedef struct { u32 w, h; u32 *px; } img_t;

#ifdef MW_NO_WEB_IMAGES      /* -DMW_NO_WEB_IMAGES: leave the decoders out (about 12 KB of kernel); <img> then always shows its alt-text box */
static struct { u32 key; u8 state; img_t im; } img_cache[1];
static inline void img_cache_flush(void) {}
static inline int img_for_src(u32 key, const u8 *s, u32 n) { (void)key; (void)s; (void)n; return 0; }
#else
/* ---------------------------------------------------------------- inflate (RFC 1951) */
typedef struct { const u8 *in; u32 inlen, inpos; u32 bitbuf; int bitcnt; u8 *out; u32 outcap, outlen; int err; } inf_t;
typedef struct { u16 count[16]; u16 symbol[288]; } inf_huff_t;

/* ---------------------------------------------------------------- helpers */
static inline u32 img_flat(u32 r, u32 g, u32 b, u32 a) {           /* blend onto white */
    if (a >= 255) return r << 16 | g << 8 | b;
    r = (r * a + 255u * (255u - a) + 127u) / 255u; g = (g * a + 255u * (255u - a) + 127u) / 255u; b = (b * a + 255u * (255u - a) + 127u) / 255u;   /* rounded, like every other blender */
    return r << 16 | g << 8 | b;
}
static inline u32 img_be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static inline u32 img_le16(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static inline u32 img_le32(const u8 *p) { return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

/* ---------------------------------------------------------------- PNG */
static inline int img_paeth(int a, int b, int c) {
    int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
    return (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
}

/* ---------------------------------------------------------------- JPEG (baseline / extended sequential Huffman) */
typedef struct { u8 bits[17]; u8 val[256]; u16 mincode[17]; int maxcode[18]; u16 valptr[17]; int ok; } jpg_huff_t;
typedef struct { const u8 *d; u32 n, pos; u32 buf; int cnt; int hit_marker; } jpg_bits_t;

int jpg_bit(jpg_bits_t *b);
static inline int jpg_recv(jpg_bits_t *b, int n) { int v = 0; while (n--) v = v << 1 | jpg_bit(b); return v; }
static inline int jpg_extend(int v, int t) { return t && v < (1 << (t - 1)) ? v - (1 << t) + 1 : v; }

static inline u8 jpg_clamp(int v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }

#define IMG_CACHE_N 12
typedef struct { u32 key; u8 state; img_t im; } img_cache_s;
extern img_cache_s img_cache[IMG_CACHE_N];
void img_cache_flush(void);
static inline int img_is_data_uri(const u8 *s, u32 n) { return n > 11 && s[0] == 'd' && s[1] == 'a' && s[2] == 't' && s[3] == 'a' && s[4] == ':' && s[5] == 'i' && s[6] == 'm'; }

/* The picture behind an <img src>. `key` identifies the value (the pool offset of the attribute, stable while a document is
 * loaded). Returns the cache slot + 1 of a decoded picture, or 0 (not a data: URI we can read; the alt text is shown). */
__attribute__((noinline)) int img_for_src(u32 key, const u8 *s, u32 n);

#endif   /* MW_NO_WEB_IMAGES */

#endif
