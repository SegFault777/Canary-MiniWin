/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MWFS_H
#define MWFS_H
#include "drivers/storage/blk.h"
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"

/* mwfs.h -- MWFS, the MiniWin File System: a small real filesystem (directories of any depth, files that grow, a free-space
 * bitmap) that lives inside any run of sectors -- a partition, a whole disk, or the tail of the install image. It replaces
 * the four fixed document slots and four fixed program slots of 1.1-alpha-8.
 *
 * On disk, all sizes in 512-byte sectors, all offsets relative to the start of the volume:
 *      0                     superblock: magic "MWF2", version, geometry, label, CRC-32 -- written LAST by mkfs, so a
 *                            half-formatted volume simply has no superblock
 *      bitmap_lba            free-space bitmap: one bit per sector of the volume (1 = in use), metadata included
 *      itable_lba            inode table: 64-byte inodes, 8 to a sector, inode 0 unused, inode 1 = the root directory
 *      data_lba..            data: file contents, directories, indirect blocks
 * An inode: type (free/file/dir), size, CRC-32 of a file's bytes, one free 32-bit field for the owner (programs keep their
 * entry offset there), eight direct sector pointers, one single-indirect and one double-indirect pointer -- a file can be
 * (8 + 128 + 128*128) sectors = 8.1 MB, far past anything a 25 KB program or 4 KB note will ever need.
 * A directory is a file of 64-byte entries (inode number, type, name of up to 31 characters), 8 to a sector.
 *
 * CRASH SAFETY, honestly: there is no journal. A save never modifies a file in place: the new contents go to a freshly
 * allocated inode, and only when they are complete does ONE directory-entry sector write switch the name over to it (the old
 * inode is freed afterwards). Cut the power before that write and the old file is intact; after it, the new one is. What a
 * crash can leave behind is garbage -- an inode or sectors nobody points at -- never a half-written file; mwfs_check()
 * finds that garbage and (with fix) gives it back. Directory edits are one-sector writes too. */

#define MWFS_MAGIC        0x3246574Du            /* "MWF2" little-endian */
#define MWFS_VERSION      1
#define MWFS_INO_SIZE     64
#define MWFS_NDIRECT      8
#define MWFS_PTRS         128                    /* sector pointers per indirect sector */
#define MWFS_NAME_MAX     31
#define MWFS_DENT_SIZE    64
#define MWFS_MAX_INODES   16384
#define MWFS_MIN_INODES   128         /* a folder per program needs them (1.1-alpha-15-am; was 32) */
#define MWFS_ROOT_INO     1

#define MWFS_T_FREE 0
#define MWFS_T_FILE 1
#define MWFS_T_DIR  2

#define MWFS_OK          0
#define MWFS_E_IO        1
#define MWFS_E_FULL      2
#define MWFS_E_NOENT     3
#define MWFS_E_EXIST     4
#define MWFS_E_NOTDIR    5
#define MWFS_E_ISDIR     6
#define MWFS_E_NOTEMPTY  7
#define MWFS_E_NAME      8
#define MWFS_E_CORRUPT   9
#define MWFS_E_TOOBIG    10
#define MWFS_E_NOFS      11                      /* no MWFS superblock here */
#define MWFS_E_SMALL     12
#define MWFS_E_PERM      13                      /* a mount point or other place that is not a normal directory */
#define MWFS_E_XDEV      14
#define MWFS_E_RO        15                      /* a system directory: only root (in the terminal) may change it */

const char *mwfs_err_text(int e);

typedef struct {
    u8  used;
    int dev;                                     /* blk.h device index */
    u32 base;                                    /* absolute first sector */
    u32 sectors;                                 /* length, as the superblock says */
    u32 inode_count, bitmap_lba, bitmap_sectors, itable_lba, itable_sectors, data_lba;
    u32 cur_blk, cur_ino;                        /* next-fit allocation cursors */
    char id[16];                                 /* "ide101", or "root" */
    char label[16];
} mwfs_vol_t;

typedef struct {
    u16 type, flags;
    u32 size, crc, aux, nblocks;
    u32 direct[MWFS_NDIRECT];
    u32 ind, dind, gen;
} mwfs_ino_t;                                    /* exactly 64 bytes */
typedef char mwfs_assert_inode_size[sizeof(mwfs_ino_t) == MWFS_INO_SIZE ? 1 : -1];

/* ---------------------------------------------------------------- modified time
 * The inode's `gen` field was reserved from day one and never used, so it carries the "modified" stamp -- no format change:
 * an old disk simply has 0 there, which MiniFiles shows as a dash. The stamp is the FAT/DOS packed date-time (year-1980 in
 * bits 25-31, month 21-24, day 16-20, hour 11-15, minute 5-10, seconds/2 in 0-4) because it sorts as a plain integer.
 * mwfs.h has no clock of its own (it must build on the host too): the kernel hands it one with mwfs_clock_fn. */
extern u32 (*mwfs_clock_fn)(void);
static inline u32 mwfs_now(void) { return mwfs_clock_fn ? mwfs_clock_fn() : 0; }
/* ---------------------------------------------------------------- small helpers */
static inline void mwfs_zero(void *p, u32 n) { u8 *b = (u8 *)p; for (u32 i = 0; i < n; i++) b[i] = 0; }
static inline void mwfs_copy(void *d, const void *s, u32 n) { u8 *a = (u8 *)d; const u8 *b = (const u8 *)s; for (u32 i = 0; i < n; i++) a[i] = b[i]; }
static inline u32 mwfs_crc32_update(u32 crc, const u8 *data, u32 n) {
    for (u32 i = 0; i < n; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (u32)(-(i32)(crc & 1u)));
    }
    return crc;
}
int mwfs_name_ok(const char *name);
static inline int mwfs_name_eq(const char *a, const char *b) {          /* case-insensitive, like the DOS names these imitate */
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'a' && x <= 'z') x = (char)(x - 32);
        if (y >= 'a' && y <= 'z') y = (char)(y - 32);
        if (x != y) return 0;
        if (!x) return 1;
    }
}
static inline void mwfs_strcpy(char *dst, const char *src, u32 n) {
    u32 i = 0;
    for (; i + 1 < n && src[i]; i++) dst[i] = src[i];
    for (; i < n; i++) dst[i] = 0;
}

extern void (*mwfs_between_sectors)(const void *p);     /* see mwfs.c */

static inline int mwfs_rd(mwfs_vol_t *v, u32 lba, void *buf) { return lba < v->sectors && blk_read(v->dev, v->base + lba, buf); }
static inline int mwfs_wr(mwfs_vol_t *v, u32 lba, const void *buf) { return lba < v->sectors && blk_write(v->dev, v->base + lba, buf); }

/* ---------------------------------------------------------------- the free-space bitmap */
static inline int mwfs_bit_get(mwfs_vol_t *v, u32 lba) {                /* 1 / 0, or -1 on an I/O error */
    u8 b[512];
    if (!mwfs_rd(v, v->bitmap_lba + lba / 4096, b)) return -1;
    u32 off = lba % 4096;
    return (b[off >> 3] >> (off & 7)) & 1;
}
static inline int mwfs_bit_set(mwfs_vol_t *v, u32 lba, int on) {
    u8 b[512];
    u32 s = v->bitmap_lba + lba / 4096, off = lba % 4096;
    if (!mwfs_rd(v, s, b)) return 0;
    if (on) b[off >> 3] |= (u8)(1u << (off & 7)); else b[off >> 3] &= (u8)~(1u << (off & 7));
    return mwfs_wr(v, s, b);
}
/* Next-fit allocation: scans the bitmap from where the last allocation ended, wraps once. 0 = no free sector (a real
 * data sector is never 0: the superblock lives there). */
u32 mwfs_alloc(mwfs_vol_t *v);
static inline void mwfs_free_sector(mwfs_vol_t *v, u32 lba) {
    if (lba >= v->data_lba && lba < v->sectors) mwfs_bit_set(v, lba, 0);
}

/* ---------------------------------------------------------------- inodes */
static inline int mwfs_ino_get(mwfs_vol_t *v, u32 ino, mwfs_ino_t *out) {
    u8 b[512];
    if (ino == 0 || ino >= v->inode_count) return 0;
    if (!mwfs_rd(v, v->itable_lba + ino / 8, b)) return 0;
    mwfs_copy(out, b + (ino % 8) * MWFS_INO_SIZE, MWFS_INO_SIZE);
    return 1;
}
static inline int mwfs_ino_put(mwfs_vol_t *v, u32 ino, const mwfs_ino_t *in) {
    u8 b[512];
    if (ino == 0 || ino >= v->inode_count) return 0;
    if (!mwfs_rd(v, v->itable_lba + ino / 8, b)) return 0;
    mwfs_copy(b + (ino % 8) * MWFS_INO_SIZE, in, MWFS_INO_SIZE);
    return mwfs_wr(v, v->itable_lba + ino / 8, b);
}

/* ---------------------------------------------------------------- mapping a file's sectors */
static inline int mwfs_new_zeroed(mwfs_vol_t *v, u32 *out) {
    u8 z[512];
    mwfs_zero(z, 512);
    u32 l = mwfs_alloc(v);
    if (!l) return MWFS_E_FULL;
    if (!mwfs_wr(v, l, z)) return MWFS_E_IO;
    *out = l;
    return MWFS_OK;
}

/* Reads up to len bytes at off; returns the number of bytes read (0 at/after the end), or -1 on an I/O error. */
int mwfs_pread(mwfs_vol_t *v, mwfs_ino_t *ino, u32 off, u8 *buf, u32 len);

/* Gives back every sector a file or directory owns (data and indirect), and empties the inode's pointers. */
void mwfs_free_blocks(mwfs_vol_t *v, mwfs_ino_t *ino);
static inline void mwfs_ino_release(mwfs_vol_t *v, u32 ino) {            /* free an inode and everything under it */
    mwfs_ino_t t;
    if (!mwfs_ino_get(v, ino, &t)) return;
    mwfs_free_blocks(v, &t);
    mwfs_zero(&t, sizeof t);
    mwfs_ino_put(v, ino, &t);
}

/* ---------------------------------------------------------------- directories */
typedef struct { u32 ino; u8 type; char name[MWFS_NAME_MAX + 1]; } mwfs_dirent_t;

/* idx-th USED entry of a directory. 1 = filled in, 0 = no more, -1 = error. */
int mwfs_dir_nth(mwfs_vol_t *v, u32 dino, u32 idx, mwfs_dirent_t *out);

/* Every USED entry of a directory in ONE pass over its sectors (mwfs_dir_nth() restarts from the first sector for each index, so
 * listing n entries with it reads O(n^2/8) sectors -- fine for a shell command, not for a file manager redrawing a folder).
 * fn returns 0 to stop early. 0 = walked (or stopped), -1 = the directory could not be read. */
typedef int (*mwfs_dirent_fn)(const mwfs_dirent_t *e, void *ctx);
int mwfs_dir_each(mwfs_vol_t *v, u32 dino, mwfs_dirent_fn fn, void *ctx);

int mwfs_dir_find(mwfs_vol_t *v, u32 dino, const char *name, u32 *ino_out, u8 *type_out, u32 *sec_out, u32 *ent_out);
static inline int mwfs_dir_lookup(mwfs_vol_t *v, u32 dino, const char *name, u32 *ino_out, u8 *type_out) {
    return mwfs_dir_find(v, dino, name, ino_out, type_out, 0, 0);
}

/* A file's extension is lower case (1.1-alpha-15-al): "NOTEPAD.MWP" is written and listed as "NOTEPAD.mwp". Names are compared without case
 * anyway, so a volume made before needs no conversion. Folders keep their names, and a name that starts with its only dot has no extension. */
static inline void mwfs_lower_ext(char *name) {
    int dot = 0;
    for (int i = 1; name[i]; i++) if (name[i] == '.') dot = i;
    if (dot) for (int i = dot + 1; name[i]; i++) if (name[i] >= 'A' && name[i] <= 'Z') name[i] = (char)(name[i] + 32);
}

static inline void mwfs_dent_fill(u8 *p, u32 ino, u8 type, const char *name) {
    mwfs_zero(p, MWFS_DENT_SIZE);
    p[0] = (u8)ino; p[1] = (u8)(ino >> 8); p[2] = (u8)(ino >> 16); p[3] = (u8)(ino >> 24);
    p[4] = type;
    u32 nl = 0; while (name[nl] && nl < MWFS_NAME_MAX) nl++;
    p[5] = (u8)nl;
    for (u32 k = 0; k < nl; k++) p[6 + k] = (u8)name[k];
    if (type == MWFS_T_FILE) {
        char low[MWFS_NAME_MAX + 1];
        for (u32 k = 0; k < nl; k++) low[k] = name[k];
        low[nl] = 0; mwfs_lower_ext(low);
        for (u32 k = 0; k < nl; k++) p[6 + k] = (u8)low[k];
    }
}

static inline int mwfs_dir_remove(mwfs_vol_t *v, u32 dino, const char *name) {
    u32 sec, ent;
    int e = mwfs_dir_find(v, dino, name, 0, 0, &sec, &ent);
    if (e != MWFS_OK) return e;
    u8 b[512];
    if (!mwfs_rd(v, sec, b)) return MWFS_E_IO;
    mwfs_zero(b + ent * MWFS_DENT_SIZE, MWFS_DENT_SIZE);
    return mwfs_wr(v, sec, b) ? MWFS_OK : MWFS_E_IO;
}
/* Points an existing entry at another inode: the single-sector write that makes a replace atomic. */
static inline int mwfs_dir_retarget(mwfs_vol_t *v, u32 dino, const char *name, u32 ino) {
    u32 sec, ent;
    int e = mwfs_dir_find(v, dino, name, 0, 0, &sec, &ent);
    if (e != MWFS_OK) return e;
    u8 b[512];
    if (!mwfs_rd(v, sec, b)) return MWFS_E_IO;
    u8 *p = b + ent * MWFS_DENT_SIZE;
    p[0] = (u8)ino; p[1] = (u8)(ino >> 8); p[2] = (u8)(ino >> 16); p[3] = (u8)(ino >> 24);
    return mwfs_wr(v, sec, b) ? MWFS_OK : MWFS_E_IO;
}
static inline int mwfs_dir_is_empty(mwfs_vol_t *v, u32 dino) {
    mwfs_dirent_t t;
    return mwfs_dir_nth(v, dino, 0, &t) == 0;
}

/* Creates or atomically replaces the file `name` in directory dino with `len` bytes. `aux` is the owner's free field. */
int mwfs_file_put(mwfs_vol_t *v, u32 dino, const char *name, const u8 *data, u32 len, u32 aux);
/* Copies the file src_ino of volume sv into directory ddir of volume dv under `name` (atomically replacing), 512 bytes at a time. */
int mwfs_file_copy(mwfs_vol_t *sv, u32 src_ino, mwfs_vol_t *dv, u32 ddir, const char *name);
/* Reads a whole file into dst (at most max bytes); *len is its real size. Returns MWFS_E_TOOBIG when it does not fit. */
static inline int mwfs_file_get(mwfs_vol_t *v, u32 ino, u8 *dst, u32 max, u32 *len) {
    mwfs_ino_t t;
    if (!mwfs_ino_get(v, ino, &t)) return MWFS_E_IO;
    if (t.type != MWFS_T_FILE) return MWFS_E_ISDIR;
    if (len) *len = t.size;
    if (t.size > max) return MWFS_E_TOOBIG;
    int n = t.size ? mwfs_pread(v, &t, 0, dst, t.size) : 0;
    return (n < 0 || (u32)n != t.size) ? MWFS_E_IO : MWFS_OK;
}
/* Reads a file and compares it with the CRC stored at save time. 1 = matches, 0 = damaged or unreadable. */
int mwfs_file_verify(mwfs_vol_t *v, u32 ino);
int mwfs_mkdir(mwfs_vol_t *v, u32 dino, const char *name, u32 *ino_out);
/* Removes a file, or an EMPTY directory. The entry goes first (so a crash leaves garbage, not a dangling name). */
static inline int mwfs_unlink(mwfs_vol_t *v, u32 dino, const char *name) {
    u32 ino; u8 type;
    int e = mwfs_dir_lookup(v, dino, name, &ino, &type);
    if (e != MWFS_OK) return e;
    if (type == MWFS_T_DIR && !mwfs_dir_is_empty(v, ino)) return MWFS_E_NOTEMPTY;
    e = mwfs_dir_remove(v, dino, name);
    if (e != MWFS_OK) return e;
    mwfs_ino_release(v, ino);
    return MWFS_OK;
}
/* Moves/renames inside one volume. The new entry is written first, the old one removed second: a crash in between leaves
 * the object reachable under BOTH names, never under none. An existing FILE at the destination is replaced. */
int mwfs_rename(mwfs_vol_t *v, u32 from_dir, const char *from, u32 to_dir, const char *to);

/* ---------------------------------------------------------------- formatting and mounting */
#define MWFS_SB_CRC_OFF 44
static inline u32 mwfs_le(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static inline void mwfs_put(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }

/* Lays a fresh, empty filesystem over the whole volume (v->dev/base/sectors must be set). Everything in the volume is lost. */
int mwfs_mkfs(mwfs_vol_t *v, const char *label);

/* Reads the superblock of the volume at v->dev/base (v->sectors = how many sectors the region really has) and fills in the
 * geometry. MWFS_E_NOFS when there is none, MWFS_E_CORRUPT when there is one that does not add up. */
int mwfs_open(mwfs_vol_t *v);

/* Free space, in sectors, by counting zero bits (a bitmap scan: fine for `ls`/`part info`, not for a hot path). */
u32 mwfs_free_count(mwfs_vol_t *v);

/* ---------------------------------------------------------------- fsck */
typedef struct { u32 files, dirs, orphans, bad_entries, bad_blocks, unmarked, leaked, damaged_files, dup_links, fixed; int skipped_leak_scan, incomplete; } mwfs_report_t;

static inline int mwfs_chk_bit(const u8 *set, u32 i) { return (set[i >> 3] >> (i & 7)) & 1; }
static inline void mwfs_chk_set(u8 *set, u32 i) { set[i >> 3] |= (u8)(1u << (i & 7)); }

/* Calls fn(lba, ctx) for every sector an inode owns (data and indirect ones). Stops and returns 0 if fn returns 0. */
typedef int (*mwfs_block_fn)(u32 lba, void *ctx);

typedef struct { mwfs_vol_t *v; mwfs_report_t *r; int fix; u32 ino; } mwfs_chk_ctx_t;
static inline int mwfs_chk_block(u32 lba, void *vc) {
    mwfs_chk_ctx_t *c = (mwfs_chk_ctx_t *)vc;
    if (lba < c->v->data_lba || lba >= c->v->sectors) { c->r->bad_blocks++; return 1; }
    int bit = mwfs_bit_get(c->v, lba);
    if (bit == 0) { c->r->unmarked++; if (c->fix && mwfs_bit_set(c->v, lba, 1)) c->r->fixed++; }
    return 1;
}
#define MWFS_CHK_STACK 256

typedef struct { u8 *shadow; u32 lo, hi; } mwfs_leak_ctx_t;
static inline int mwfs_leak_mark(u32 lba, void *vc) {
    mwfs_leak_ctx_t *c = (mwfs_leak_ctx_t *)vc;
    if (lba >= c->lo && lba < c->hi) c->shadow[(lba - c->lo) >> 3] |= (u8)(1u << ((lba - c->lo) & 7));
    return 1;
}

/* Checks (and with fix != 0 repairs) a mounted volume: every directory entry must point at a live inode of the right type,
 * every sector an inode owns must be inside the data area and marked used, every file must match its CRC, inodes nobody
 * points at are orphans, and used sectors nobody owns are leaks. Orphans and leaks are what a crash mid-save leaves. */
int mwfs_check(mwfs_vol_t *v, int fix, mwfs_report_t *r);
#endif
