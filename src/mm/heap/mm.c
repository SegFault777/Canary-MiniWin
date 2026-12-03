/* SPDX-License-Identifier: GPL-3.0-only */
/* mm.c -- the definitions of mm/heap/mm.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "mm/heap/mm.h"
#include "kernel/types.h"

static u8  *mm_base = 0;                        /* first managed page (also where the bitmap starts) */

static u32 mm_npages = 0;

static u32 mm_bitmap_pages = 0;

static u32 mm_hint = 0;

static u32 mm_free_pg = 0;

u8  *mm_bitmap = 0;

static mm_chunk_t mm_chunks[MM_CHUNK_MAX];

static u32 mm_stat_allocs = 0;

static u32 mm_stat_frees = 0;

static u32 mm_stat_bad_frees = 0;

static u32 mm_stat_failed = 0;

/* Takes [base, base+bytes) (page aligned) as the managed range. Its first pages become the bitmap. 1 = ok. */
static int mm_init_region(void *base, u32 bytes) {
    u32 n = bytes / MM_PAGE;
    if (!base || n < 8 || ((unsigned long)base & (MM_PAGE - 1))) return 0;
    mm_base = (u8 *)base; mm_npages = n; mm_bitmap = mm_base;
    mm_bitmap_pages = (n / 8 + MM_PAGE - 1) / MM_PAGE;
    for (u32 i = 0; i < mm_bitmap_pages * MM_PAGE; i++) mm_bitmap[i] = 0;
    for (u32 p = 0; p < mm_bitmap_pages; p++) mm_bit_set(p);               /* the bitmap pages are never handed out */
    mm_free_pg = n - mm_bitmap_pages; mm_hint = mm_bitmap_pages;
    for (int i = 0; i < MM_CHUNK_MAX; i++) { mm_chunks[i].base = 0; mm_chunks[i].bytes = 0; }
    mm_stat_allocs = mm_stat_frees = mm_stat_bad_frees = mm_stat_failed = 0;
    return 1;
}

/* n contiguous pages (n >= 1), or 0. The pages are NOT cleared unless zero is set. */
void *mm_pages_alloc_z(u32 n, int zero) {
    if (!mm_base || n == 0 || n > mm_free_pg) { mm_stat_failed++; return 0; }
    for (u32 pass = 0; pass < 2; pass++) {
        u32 start = pass == 0 ? mm_hint : mm_bitmap_pages, end = pass == 0 ? mm_npages : mm_hint + n;
        if (end > mm_npages) end = mm_npages;
        u32 run = 0;
        for (u32 p = start; p < end; p++) {
            if (mm_bit(p)) { run = 0; continue; }
            if (++run == n) {
                u32 first = p + 1 - n;
                for (u32 q = first; q <= p; q++) mm_bit_set(q);
                mm_free_pg -= n; mm_hint = p + 1 < mm_npages ? p + 1 : mm_bitmap_pages;
                u8 *r = mm_base + (unsigned long)first * MM_PAGE;
                if (zero) for (u32 i = 0; i < n * MM_PAGE; i++) r[i] = 0;
                return r;
            }
        }
    }
    mm_stat_failed++;
    return 0;
}

void *mm_pages_alloc(u32 n)  { return mm_pages_alloc_z(n, 0); }

void *mm_page_alloc(void)    { return mm_pages_alloc_z(1, 1); }

/* Gives n pages back. A pointer that is not a page boundary inside the range, or pages that are not allocated, is counted and refused. */
int mm_pages_free(void *p, u32 n) {
    unsigned long off = (unsigned long)((u8 *)p - mm_base);
    if (!mm_base || (u8 *)p < mm_base || (off & (MM_PAGE - 1)) || n == 0) { mm_stat_bad_frees++; return 0; }
    u32 first = (u32)(off / MM_PAGE);
    if (first < mm_bitmap_pages || first + n > mm_npages) { mm_stat_bad_frees++; return 0; }
    for (u32 q = first; q < first + n; q++) if (!mm_bit(q)) { mm_stat_bad_frees++; return 0; }      /* all or nothing */
    for (u32 q = first; q < first + n; q++) mm_bit_clr(q);
    mm_free_pg += n;
    if (first < mm_hint) mm_hint = first;
    return 1;
}

static mm_chunk_t *mm_chunk_of(const void *p) {
    for (int i = 0; i < MM_CHUNK_MAX; i++) if (mm_chunks[i].base && (const u8 *)p >= mm_chunks[i].base + MM_HDR && (const u8 *)p < mm_chunks[i].base + mm_chunks[i].bytes) return &mm_chunks[i];
    return 0;
}

static mm_chunk_t *mm_chunk_add(u32 need_block) {
    for (int i = 0; i < MM_CHUNK_MAX; i++) {
        if (mm_chunks[i].base) continue;
        u32 pages = (need_block + MM_PAGE - 1) / MM_PAGE;
        if (pages < MM_CHUNK_MIN_PG) pages = MM_CHUNK_MIN_PG;
        u8 *b = (u8 *)mm_pages_alloc_z(pages, 0);
        if (!b) return 0;
        mm_chunks[i].base = b; mm_chunks[i].bytes = pages * MM_PAGE;
        mm_hdr_t *h = (mm_hdr_t *)b;
        h->size = mm_chunks[i].bytes; h->prev_size = 0; h->magic = MM_MAGIC_FREE; h->pad = 0;
        return &mm_chunks[i];
    }
    return 0;
}

/* Carves `need` bytes (header included, a multiple of 16) out of free block h; the rest, if worth a block, stays free. */
static void *mm_carve(mm_chunk_t *c, mm_hdr_t *h, u32 need) {
    if (h->size >= need + MM_HDR + 16u) {
        mm_hdr_t *r = (mm_hdr_t *)((u8 *)h + need);
        r->size = h->size - need; r->prev_size = need; r->magic = MM_MAGIC_FREE; r->pad = 0;
        mm_hdr_t *after = mm_next(c, r);
        if (after) after->prev_size = r->size;
        h->size = need;
    }
    h->magic = MM_MAGIC_USED;
    return (u8 *)h + MM_HDR;
}

void *kmalloc(u32 n) {
    if (n == 0 || n > MM_MAX_TOP / 2) { mm_stat_failed++; return 0; }
    u32 need = mm_round(n) + MM_HDR;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < MM_CHUNK_MAX; i++) {
            mm_chunk_t *c = &mm_chunks[i];
            if (!c->base) continue;
            for (mm_hdr_t *h = (mm_hdr_t *)c->base; h; h = mm_next(c, h)) {
                if (h->magic != MM_MAGIC_FREE && h->magic != MM_MAGIC_USED) { mm_stat_bad_frees++; return 0; }    /* a smashed header: stop walking, report */
                if (h->magic == MM_MAGIC_FREE && h->size >= need) { mm_stat_allocs++; return mm_carve(c, h, need); }
                if (h->size < MM_HDR) break;
            }
        }
        if (pass == 0) {                                   /* nothing fits: grow the heap by one chunk big enough for this */
            mm_chunk_t *c = mm_chunk_add(need);
            if (!c) { mm_stat_failed++; return 0; }
        }
    }
    mm_stat_failed++;
    return 0;
}

void *kzalloc(u32 n) {
    u8 *p = (u8 *)kmalloc(n);
    if (p) { u32 m = mm_round(n); for (u32 i = 0; i < m; i++) p[i] = 0; }
    return p;
}

u32 mm_usable(const void *p) {                       /* payload bytes of a live block, 0 for anything else */
    mm_chunk_t *c = mm_chunk_of(p);
    if (!c || ((unsigned long)((const u8 *)p - c->base) & 15u)) return 0;
    const mm_hdr_t *h = (const mm_hdr_t *)((const u8 *)p - MM_HDR);
    return h->magic == MM_MAGIC_USED ? h->size - MM_HDR : 0;
}

/* 1 = freed, 0 = refused (not ours, already free, or its header is damaged). */
int kfree(void *p) {
    if (!p) return 1;
    mm_chunk_t *c = mm_chunk_of(p);
    if (!c || ((unsigned long)((u8 *)p - c->base) & 15u)) { mm_stat_bad_frees++; return 0; }
    mm_hdr_t *h = (mm_hdr_t *)((u8 *)p - MM_HDR);
    if (h->magic != MM_MAGIC_USED || h->size < MM_HDR + 16u || (u8 *)h + h->size > c->base + c->bytes) { mm_stat_bad_frees++; return 0; }
    h->magic = MM_MAGIC_FREE;
    mm_stat_frees++;
    mm_hdr_t *n = mm_next(c, h);
    if (n && n->magic == MM_MAGIC_FREE) { h->size += n->size; n->magic = 0; n = mm_next(c, h); if (n) n->prev_size = h->size; }       /* merge forward */
    mm_hdr_t *pr = mm_prev(c, h);
    if (pr && pr->magic == MM_MAGIC_FREE) { pr->size += h->size; h->magic = 0; h = pr; n = mm_next(c, h); if (n) n->prev_size = h->size; }   /* merge backward */
    if (h->size == c->bytes && c != &mm_chunks[0]) {                    /* the whole chunk is free again: back to the page allocator */
        u8 *b = c->base; u32 pages = c->bytes / MM_PAGE;
        c->base = 0; c->bytes = 0;
        mm_pages_free(b, pages);
    }
    return 1;
}

static void *krealloc(void *p, u32 n) {
    if (!p) return kmalloc(n);
    if (n == 0) { kfree(p); return 0; }
    u32 have = mm_usable(p);
    if (!have) { mm_stat_bad_frees++; return 0; }
    if (n <= have) return p;                                  /* shrinking or fitting: the block stays (no split, keeps this simple) */
    u8 *q = (u8 *)kmalloc(n);
    if (!q) return 0;                                         /* the old block is left alone, as C says */
    for (u32 i = 0; i < have; i++) q[i] = ((u8 *)p)[i];
    kfree(p);
    return q;
}

/* ---------------------------------------------------------------- numbers and checks */
void mm_stats(mm_stats_t *s) {
    s->total_pages = mm_npages - mm_bitmap_pages; s->free_pages = mm_free_pg; s->used_pages = s->total_pages - mm_free_pg;
    s->heap_chunks = s->heap_bytes = s->heap_used = s->heap_free = s->heap_largest_free = 0;
    for (int i = 0; i < MM_CHUNK_MAX; i++) {
        mm_chunk_t *c = &mm_chunks[i];
        if (!c->base) continue;
        s->heap_chunks++; s->heap_bytes += c->bytes;
        for (mm_hdr_t *h = (mm_hdr_t *)c->base; h; h = mm_next(c, h)) {
            if (h->size < MM_HDR) break;
            if (h->magic == MM_MAGIC_USED) s->heap_used += h->size;
            else if (h->magic == MM_MAGIC_FREE) { s->heap_free += h->size; if (h->size - MM_HDR > s->heap_largest_free) s->heap_largest_free = h->size - MM_HDR; }
            else break;
        }
    }
    s->allocs = mm_stat_allocs; s->frees = mm_stat_frees; s->bad_frees = mm_stat_bad_frees; s->failed_allocs = mm_stat_failed;
}

/* Walks every heap block: headers must carry a valid magic, sizes must chain exactly to the end of the chunk, each block's
 * prev_size must equal the size of the block before it, and no two free blocks may sit side by side (they would have merged).
 * Also recounts the bitmap against the free-page counter. Returns the number of problems found (0 = healthy). */
int mm_check(void) {
    int bad = 0;
    for (int i = 0; i < MM_CHUNK_MAX; i++) {
        mm_chunk_t *c = &mm_chunks[i];
        if (!c->base) continue;
        u32 seen = 0, prev = 0; int prev_free = 0;
        for (mm_hdr_t *h = (mm_hdr_t *)c->base; h; h = mm_next(c, h)) {
            if (h->magic != MM_MAGIC_USED && h->magic != MM_MAGIC_FREE) { bad++; break; }
            if (h->size < MM_HDR + 16u || (h->size & 15u) || seen + h->size > c->bytes) { bad++; break; }
            if (h->prev_size != prev) bad++;
            int fr = h->magic == MM_MAGIC_FREE;
            if (fr && prev_free) bad++;
            seen += h->size; prev = h->size; prev_free = fr;
        }
        if (seen != c->bytes) bad++;
    }
    u32 clear = 0;
    for (u32 p = mm_bitmap_pages; p < mm_npages; p++) if (!mm_bit(p)) clear++;
    if (clear != mm_free_pg) bad++;
    return bad;
}

int mm_init_boot(void) {
    u32 total_kb = *(volatile u32 *)0x9200;
    u32 top = total_kb >= (MM_MAX_TOP / 1024u) ? MM_MAX_TOP : total_kb * 1024u;
    if (top <= MW_MM_FIRST_ADDR + 64u * 1024u) return 0;                 /* nothing worth managing (VGA_MIN_RAM_KB would already have refused to boot) */
    return mm_init_region((void *)(unsigned long)MW_MM_FIRST_ADDR, top - MW_MM_FIRST_ADDR);
}

