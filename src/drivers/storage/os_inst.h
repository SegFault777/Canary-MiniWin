/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef OS_INST_H
#define OS_INST_H
#include "drivers/storage/blk.h"
#include "fs/mwfs/mwfs.h"
#include "kernel/types.h"
#include "drivers/storage/storage.h"
#include "fs/mwfs/fs.h"
#include "chain_mbr.h"

/* os_inst.h -- copies the running MiniWin onto another storage area (the terminal's `os-inst <id> [<arch>]`).
 *
 * WHAT GETS WRITTEN. One complete installation = the layout of fs.h, starting at the target's first sector (the whole
 * device for "<type><n>00", or the partition's first sector):
 *     LBA 0          the boot sector (src/arch/i386/boot/boot.asm) with its install fields patched: where this installation starts,
 *                    and a fresh random install id (so the kernel can find its own disk again at boot)
 *     LBA 1..1028    stage 2 + the kernel                     } copied from the disk MiniWin booted from
 *     LBA 1029..1732 the icon catalog                         }
 *     LBA 1733..     a FRESH, EMPTY root filesystem (MWFS), formatted over the rest of the target (up to 8 GB of it; a
 *                    bigger partition keeps its tail for `part format` + `part mount`). A new system starts with NO
 *                    user data, and stale bytes in the target can never be mistaken for a file.
 * <arch> is the processor architecture the installation is for. MiniWin is a 32-bit x86 system, so the only values with
 * a meaning today are x86 / i386 / ia32 / i686 / 32; anything else is refused with a clear message instead of writing an
 * installation that could not start.
 *
 * HOW IT STAYS SAFE.
 *   - The target was already vetted by st_resolve() (exists, real partition, big enough, not where MiniWin is
 *     running). The terminal also makes the user confirm before this ever starts.
 *   - Sector 0 -- the one that makes the area bootable -- is written LAST. An install that fails or is interrupted
 *     part-way therefore never looks bootable, and when installing to a whole device the old partition table
 *     survives until the very last write.
 *   - Everything is read back and compared before the install is declared successful.
 *   - The disk's own MBR boot code is never overwritten: only if the MBR code area (bytes 0-445) is entirely blank
 *     does os-inst add a minimal "boot the active partition" loader (and mark the target partition active). See
 *     INST_MBR_*.
 *
 * It is a state machine advanced a few sectors per main-loop pass (inst_step()), so the UI keeps drawing and the
 * terminal can print progress while ~6000 sector operations go by. */

#define INST_PHASE_IDLE      0
#define INST_PHASE_WRITE     1
#define INST_PHASE_VERIFY    2
#define INST_PHASE_BOOTCODE  3
#define INST_PHASE_DONE      4
#define INST_PHASE_FAILED    5

#define INST_ERR_NONE         0
#define INST_ERR_READ_SOURCE  1   /* could not read MiniWin's own disk */
#define INST_ERR_WRITE        2   /* the target refused a sector */
#define INST_ERR_READ_TARGET  3   /* could not read the target back */
#define INST_ERR_VERIFY       4   /* what is on the target is not what was written */
#define INST_ERR_FORMAT       5   /* the root filesystem could not be written or did not read back */

/* What happened to the DISK's boot sector (relevant for partition installs only) */
#define INST_MBR_NONE         0   /* whole-device install: sector 0 is MiniWin's own boot sector, nothing to chain */
#define INST_MBR_CHAIN        1   /* blank MBR code area: chain loader written, the partition marked active */
#define INST_MBR_KEPT         2   /* the disk already has boot code: left untouched */
#define INST_MBR_UNSUPPORTED  3   /* blank, but this partition cannot be started by the chain loader (logical / GPT) */

typedef struct {
    int phase;
    st_target_t t;
    u32 id;               /* the install id patched into the new boot sector */
    u32 next;             /* position in the current phase (0 .. INST_COPY_SECTORS) */
    int formatted;        /* the root filesystem has been written */
    u32 root_sectors;     /* how big a root volume this installation gets */
    int fmt_err;          /* mwfs error from the format, if any */
    int err;
    u32 err_lba;          /* the installation-relative sector the error is about */
    int mbr_result;
} inst_job_t;
extern inst_job_t inst;

/* 1 while the live disc's INSTALL window (apps/installer.h) is the one stepping the job; the terminal's poll then leaves it alone. Cleared
 * when that window goes away (apps/progwin.h pw_free_run), so a job whose window was closed half-way is finished by the terminal's poll. */
extern int inst_gui_owns;

/* A test hook: when non-zero the next job uses this id instead of a fresh one. */
extern u32 inst_id_override;

/* Is this installation-relative sector copied from the running system (vs. left zero)? */
static inline int inst_is_system_sector(u32 lba) { return lba < MW_ROOTFS_LBA; }     /* boot sector, stage 2, kernel, icon catalog */

/* The sectors that are COPIED, in the order they are written: 1, 2, ... 1732, and then 0 (see the safety notes above). The
 * root filesystem (LBA 1733 and up) is not copied but formatted, just before sector 0. */
#define INST_COPY_SECTORS MW_ROOTFS_LBA
static inline u32 inst_lba_for(u32 k) { return (k + 1) % INST_COPY_SECTORS; }

/* The architecture word of `os-inst <id> <arch>`: 1 = 32-bit x86 (what this kernel is), 0 = known but not buildable here,
 * -1 = not an architecture name. Case-insensitive. */
static inline int inst_arch_check(const char *a) {
    static const char *const ok[] = { "x86", "i386", "i486", "i586", "i686", "ia32", "32" };
    static const char *const other[] = { "x64", "x86_64", "x86-64", "amd64", "arm", "arm64", "aarch64", "riscv", "riscv64", "ppc", "mips", "64" };
    for (unsigned i = 0; i < sizeof ok / sizeof *ok; i++) if (mwfs_name_eq(a, ok[i])) return 1;
    for (unsigned i = 0; i < sizeof other / sizeof *other; i++) if (mwfs_name_eq(a, other[i])) return 0;
    return -1;
}

/* A fresh, non-zero id that differs from the running system's. TSC + ticks-ish noise + the previous id through an
 * xorshift: unique enough to tell two installations apart (it is an identifier, not a secret). */
static inline u32 inst_new_id(u32 running_id) {
    if (inst_id_override) return inst_id_override;
    u32 lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    u32 x = lo ^ (hi * 0x9E3779B1u) ^ (running_id * 1664525u + 1013904223u);
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    if (x == 0 || x == running_id) x = 0xA5C3E11Du ^ running_id;
    if (x == 0) x = 1;
    return x;
}

/* Starts a job for a target that st_resolve() accepted. */
static inline void inst_begin(const st_target_t *t, u32 running_id) {
    inst.t = *t;
    inst.id = inst_new_id(running_id);
    inst.phase = INST_PHASE_WRITE;
    inst.next = 0; inst.err = INST_ERR_NONE; inst.err_lba = 0; inst.mbr_result = INST_MBR_NONE;
    inst.formatted = 0; inst.fmt_err = 0;
    u32 room = t->sectors > MW_ROOTFS_LBA ? t->sectors - MW_ROOTFS_LBA : 0;
    inst.root_sectors = room > 16u * 1024u * 1024u ? 16u * 1024u * 1024u : room;       /* 8 GB: the bitmap walk of `part check` stays quick */
}

static inline void inst_fail(int err, u32 lba) { inst.phase = INST_PHASE_FAILED; inst.err = err; inst.err_lba = lba; }

static inline int inst_target_write(u32 lba, const u8 *buf) {
    return blk_write(inst.t.pos, inst.t.base + lba, buf);
}
static inline int inst_target_read(u32 lba, u8 *buf) {
    for (int i = 0; i < 512; i++) buf[i] = 0;
    return blk_read(inst.t.pos, inst.t.base + lba, buf);
}

/* defined in the kernel (mm.h, ui/clock.h); the installer only uses them to copy the licence texts */
void *kmalloc(u32 n);                                                    /* mm/heap/mm.h */
int kfree(void *p);
void append_str(char *out, u32 *len, u32 outsz, const char *s);        /* ui/clock.h */

/* Advances the job by up to `budget` sectors. Returns the phase afterwards. */
int inst_step(u32 budget);

static inline int inst_active(void) { return inst.phase >= INST_PHASE_WRITE && inst.phase <= INST_PHASE_BOOTCODE; }

/* 0..100 for a progress display: writing is the first half, verifying the second. */
static inline u32 inst_percent(void) {
    if (inst.phase == INST_PHASE_WRITE)   return inst.next * 50 / INST_COPY_SECTORS;
    if (inst.phase == INST_PHASE_VERIFY)  return 50 + inst.next * 50 / INST_COPY_SECTORS;
    if (inst.phase == INST_PHASE_BOOTCODE || inst.phase == INST_PHASE_DONE) return 100;
    return 0;
}

static inline const char *inst_error_text(int e) {
    switch (e) {
        case INST_ERR_READ_SOURCE: return "could not read MiniWin's own disk";
        case INST_ERR_WRITE:       return "the target refused a write";
        case INST_ERR_READ_TARGET: return "could not read the target back";
        case INST_ERR_VERIFY:      return "what is on the target is not what was written";
        case INST_ERR_FORMAT:      return "the new filesystem could not be written to the target";
        default:                   return "";
    }
}

static inline const char *inst_mbr_text(int m) {
    switch (m) {
        case INST_MBR_CHAIN:       return "the disk had no boot code: a loader for the active partition was added and this partition was marked active";
        case INST_MBR_KEPT:        return "the disk's own boot code was left alone: point your boot manager at this partition to start MiniWin";
        case INST_MBR_UNSUPPORTED: return "this partition cannot be started by the built-in loader (logical or GPT): use a boot manager that can chainload it";
        default:                   return "";
    }
}

/* ---- what is on the target before we overwrite it (for the confirmation prompt) ---- */
typedef struct {
    int readable;
    int non_empty;        /* any non-zero byte in the first sector of the region */
    int has_mbr_sig;      /* 0x55 0xAA at the end of that sector (a boot sector or a partition table) */
    int partitions;       /* whole-device target: how many partitions are about to be destroyed */
    int miniwin;          /* the first sector carries an install id: this looks like an existing MiniWin */
} inst_probe_t;

void inst_probe(const st_target_t *t, inst_probe_t *out);

#endif
