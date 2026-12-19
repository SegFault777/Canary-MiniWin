/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_MM_H
#define MW_MM_H
#include "kernel/types.h"
#include "arch/i386/mm/memmap.h"      /* MW_RAM_BASE, MW_BIOS_RAMKB */

/* mm.h -- the kernel's memory manager (1.1-alpha-10): a page-frame allocator and a heap on top of it. (Since 1.1-alpha-15-n the frame
 * bookkeeping is Rust: src/mm/pmm/, called through include/kernel/rust.h; this file and mm.c keep the pointers, the zeroing, the heap and the numbers.)
 *
 * WHAT CHANGED. Until alpha-9 there was no allocator at all: every buffer sat at a fixed, named address (memmap.h) and
 * everything above the last fixed region (0x900000 and up -- on the usual 128 MB machine, 119 MB) was simply unused. That
 * suited a kernel whose every buffer has a known worst-case size, and it still does: the big fixed regions STAY fixed (DMA
 * buffers must not move, the HTML engine's arenas are sized once). But anything that needs "some memory, a size known only at
 * run time" -- a program asking for a work buffer, a file manager listing a large folder, a decompressor -- had nowhere to
 * ask. Now it does.
 *
 *   mm_page_alloc / mm_pages_alloc(n) / mm_pages_free   whole 4 KB pages (n contiguous), zero-filled on request; the *_zo / *_o forms name
 *                                                        an OWNER (the kernel, or a program window) -- see below
 *   kmalloc / kzalloc / krealloc / kfree                 any size, 16-byte aligned, from a heap built out of those pages
 *   mm_stats / mm_check                                  numbers for the `mem` command, and a full integrity walk
 *
 * HOW IT IS BUILT.
 *  - The managed range is [0xA00000, top of RAM) clamped to 1 GB (E801h's total, saved by stage 2 at 0x9200). Its first pages
 *    hold the frame tables (a bitmap, 1 bit per page, and an owner map, 1 byte per page), so the manager costs no .bss.
 *  - mm_pages_alloc() is first-fit over that bitmap, starting from a rolling hint so freed low pages are found again on the
 *    next wrap. Freeing a page that is not allocated is counted (mm_stat_bad_frees) and ignored, never trusted.
 *  - Every page has an OWNER: 0 is the kernel, MM_OWNER_PROG0 + i is program window i. Pages can only be given back by their owner (a
 *    program window's pages by that window, at its end); a free by somebody else is refused and counted (foreign_frees), and
 *    mm_owner_pages() says how many pages each owner holds -- the numbers `mem` and `ps` show, and the base for a memory limit.
 *    kmalloc'd blocks are the kernel's (the heap's chunks are kernel pages).
 *  - The heap is a list of up to 16 chunks, each a run of pages (64 KB minimum), divided into blocks that each start with a
 *    16-byte header: {size, size of the block before it, magic, state}. Blocks are laid out back to back, so the next block is
 *    at +size and the previous at -prev_size: freeing merges with both neighbours in O(1), and a chunk that becomes ONE free
 *    block goes back to the page allocator (except the first, so a small allocation never pays for a page-run request).
 *  - The header magic differs for used and free blocks. kfree() of a pointer that is not at a used block's payload, or of a
 *    block already freed, or of a block whose header was overwritten, is refused and counted (mm_stat_bad_frees); mm_check()
 *    walks every block and verifies the sizes chain exactly to the end of each chunk.
 *
 * WHAT IT IS NOT. There is still no paging: a pointer is a physical address, a stray write can hit anything, and a freed block
 * is not unmapped, only reusable. The allocator cannot make ring-0 code safe; it can only make a double free or a header smash
 * LOUD instead of silent. (Paging with per-program address spaces is the next step of this line of work.)
 *
 * Host-testable: tools/test/host_mm_test.c compiles this header against an ordinary array (mm_init_region).
 * Needs: io.h (u8/u16/u32), nothing else. Not re-entrant (the kernel has one thread and no interrupt-time allocations). */

#define MM_PAGE          4096u
#define MM_CHUNK_MAX     16
#define MM_CHUNK_MIN_PG  16u                    /* 64 KB: a heap chunk is never smaller */
#define MM_HDR           16u
#define MM_MAGIC_USED    0xA110C8EDu
#define MM_MAGIC_FREE    0xF4EEB10Cu
#define MM_MAX_TOP       (MW_RAM_BASE + 0x40000000u)   /* manage at most 1 GB (above the start of RAM): the bitmap stays 32 KB and the LFB/PCI hole is never reached */

typedef struct { u32 size, prev_size, magic, pad; } mm_hdr_t;     /* size/prev_size include the header; 16 bytes keeps payloads 16-aligned */
typedef struct { u8 *base; u32 bytes; } mm_chunk_t;

typedef struct {
    u32 total_pages, free_pages, used_pages;      /* the managed range, in 4 KB pages */
    u32 foreign_frees;                            /* pages somebody tried to free that belong to another owner (also counted in bad_frees) */
    u32 heap_chunks, heap_bytes, heap_used, heap_free, heap_largest_free;   /* heap_bytes = chunk bytes; used/free count payload+header */
    u32 allocs, frees, bad_frees, failed_allocs;
} mm_stats_t;

/* Filling and copying memory a page at a time. On the target these are `rep stosl` / `rep movsl` (the kernel is built -Os, where a byte loop costs about
 * four instructions per byte: 16,000 for one page, measured with sdk/examples/r3bench.c); the 64-bit host tests get a plain loop, so the sanitizers still
 * see every store. mm_copy() copies EXACTLY `bytes` bytes (the last 1 to 3 as bytes): ring3.c copies a program file into its page and must not carry
 * stale bytes of the previous program past the end of the file. Both are for memory that does not overlap. */
static inline void mm_zero(void *p, u32 bytes) {
#if defined(__i386__) || defined(MW_X86_64)
    unsigned long c = bytes / 4u; u8 *b = (u8 *)p;
    __asm__ volatile ("rep stosl" : "+D"(b), "+c"(c) : "a"(0) : "memory", "cc");
    for (u32 i = 0; i < (bytes & 3u); i++) b[i] = 0;
#else
    for (u32 i = 0; i < bytes; i++) ((u8 *)p)[i] = 0;
#endif
}
static inline void mm_copy(void *dst, const void *src, u32 bytes) {
#if defined(__i386__) || defined(MW_X86_64)
    unsigned long c = bytes / 4u; u8 *d = (u8 *)dst; const u8 *s = (const u8 *)src;
    __asm__ volatile ("rep movsl" : "+D"(d), "+S"(s), "+c"(c) : : "memory", "cc");
    for (u32 i = 0; i < (bytes & 3u); i++) d[i] = s[i];
#else
    for (u32 i = 0; i < bytes; i++) ((u8 *)dst)[i] = ((const u8 *)src)[i];
#endif
}

#define MM_OWNERS       8u                      /* owners the frame manager knows (src/mm/pmm/pmm.rs OWNERS) */
#define MM_OWNER_KERNEL 0u
#define MM_OWNER_PROG0  1u                      /* program window i (ui/window.h, PW_MAX of them) owns MM_OWNER_PROG0 + i */

/* n contiguous pages (n >= 1) for `owner`, or 0. The pages are NOT cleared unless zero is set. The short forms are the KERNEL's. */
void *mm_pages_alloc_zo(u32 n, int zero, u32 owner);
void *mm_pages_alloc_z(u32 n, int zero);
void *mm_pages_alloc(u32 n);
void *mm_page_alloc(void);
/* Gives n pages back. A pointer that is not a page boundary inside the range, pages that are not allocated, or pages of another owner is counted and
 * refused (all or nothing). mm_pages_free() is the kernel giving back its own pages. */
int mm_pages_free_o(void *p, u32 n, u32 owner);
int mm_pages_free(void *p, u32 n);
/* How many pages `owner` holds now; the largest run of free pages (walks the bitmap: for `mem`, not for hot paths). */
u32 mm_owner_pages(u32 owner);
u32 mm_largest_run_pages(void);

/* ---------------------------------------------------------------- the heap */
static inline mm_hdr_t *mm_next(const mm_chunk_t *c, mm_hdr_t *h) { u8 *n = (u8 *)h + h->size; return n >= c->base + c->bytes ? 0 : (mm_hdr_t *)n; }
static inline mm_hdr_t *mm_prev(const mm_chunk_t *c, mm_hdr_t *h) { return (u8 *)h == c->base ? 0 : (mm_hdr_t *)((u8 *)h - h->prev_size); }
static inline u32 mm_round(u32 n) { return (n + 15u) & ~15u; }

void *kmalloc(u32 n);
void *kzalloc(u32 n);
u32 mm_usable(const void *p);
/* 1 = freed, 0 = refused (not ours, already free, or its header is damaged). */
int kfree(void *p);

/* ---------------------------------------------------------------- numbers and checks */
void mm_stats(mm_stats_t *s);
/* Walks every heap block: headers must carry a valid magic, sizes must chain exactly to the end of the chunk, each block's
 * prev_size must equal the size of the block before it, and no two free blocks may sit side by side (they would have merged).
 * Also has the frame manager recount its tables against its counters. Returns the number of problems found (0 = healthy). */
int mm_check(void);

/* Boot: manage everything above the last fixed region. Stage 2 left the RAM size (KB, E801h) at 0x9200. */
#ifndef MW_MM_FIRST_ADDR
#ifdef MW_X86_64
#define MW_MM_FIRST_ADDR (MW_RAM_BASE + 0x00B00000u)    /* 1.1-alpha-15-w: the 64-bit kernel is bigger: 2 MB region (memmap.h MW_KERNEL_END) */
#else
#define MW_MM_FIRST_ADDR (MW_RAM_BASE + 0x00A00000u)    /* right after the kernel (memmap.h MW_KERNEL_END) */
#endif
#endif
int mm_init_boot(void);

#endif
