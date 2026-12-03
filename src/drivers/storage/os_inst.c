/* SPDX-License-Identifier: GPL-3.0-only */
/* os_inst.c -- the definitions of drivers/storage/os_inst.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/storage/os_inst.h"
#include "arch/i386/mm/memmap.h"
#include "chain_mbr.h"
#include "drivers/storage/ahci.h"
#include "drivers/storage/ata.h"
#include "drivers/storage/blk.h"
#include "drivers/storage/fdc.h"
#include "drivers/storage/mpt.h"
#include "drivers/storage/nvme.h"
#include "drivers/storage/storage.h"
#include "fs/mwfs/fs.h"
#include "fs/mwfs/mwfs.h"
#include "fs/vfs/vfs.h"
#include "kernel/types.h"

inst_job_t inst;

/* 1 while the live disc's INSTALL window (apps/installer.h) is the one stepping the job; the terminal's poll then leaves it alone. Cleared
 * when that window goes away (apps/progwin.h pw_free_run), so a job whose window was closed half-way is finished by the terminal's poll. */
int inst_gui_owns = 0;

/* A test hook: when non-zero the next job uses this id instead of a fresh one. */
u32 inst_id_override = 0;

/* What sector `lba` of the new installation must contain. Returns 0 if MiniWin's own disk could not be read. */
static inline int inst_expected(u32 lba, u8 *out) {
    if (inst_is_system_sector(lba)) {
        for (int i = 0; i < 512; i++) out[i] = 0;
        if (!ata_read_sector(lba, out)) return 0;                         /* the boot device, relative to MiniWin's own base */
    } else {
        for (int i = 0; i < 512; i++) out[i] = 0;
    }
    if (lba == 0) {
        *(u32 *)(out + ST_BOOT_FIELDS_OFF - 8) = 0;                       /* the LIVE magic and size (boot.asm): an installed disk is not a live disc */
        *(u32 *)(out + ST_BOOT_FIELDS_OFF - 4) = 0;
        if (blk_boot_dev == BLK_RAM_DEV)                                  /* from a live disc: drop the partition entry tools/mkiso.py put there so the BIOS */
            for (int i = 446; i < 510; i++) out[i] = 0;                   /* can emulate a hard disk -- the installed disk owns its whole span, as the stock image does */
        *(u32 *)(out + ST_BOOT_FIELDS_OFF)     = inst.t.base;             /* install_base */
        *(u32 *)(out + ST_BOOT_FIELDS_OFF + 4) = inst.id;                 /* install_id */
    }
    return 1;
}

/* After a PARTITION install: should the disk's own sector 0 learn how to start it? (see the INST_MBR_* notes) */
static inline void inst_bootcode(void) {
    if (inst.t.whole) { inst.mbr_result = INST_MBR_NONE; return; }
    u8 s[512];
    for (int i = 0; i < 512; i++) s[i] = 0;
    if (!blk_read(inst.t.pos, 0, s)) { inst.mbr_result = INST_MBR_KEPT; return; }   /* cannot even look: touch nothing */

    int blank = 1;
    for (int i = 0; i < CHAIN_MBR_SIZE; i++) if (s[i]) { blank = 0; break; }
    if (!blank) { inst.mbr_result = INST_MBR_KEPT; return; }                // somebody's boot loader lives here: hands off

    /* The chain loader boots the first ACTIVE PRIMARY partition of a classic MBR table. Anything else (a logical
     * partition, a GPT disk, a missing table) cannot be started this way. */
    if (st_scheme(inst.t.pos) != ST_SCHEME_MBR || inst.t.partition.is_gpt || inst.t.part < 1 || inst.t.part > 4) {
        inst.mbr_result = INST_MBR_UNSUPPORTED;
        return;
    }
    for (int i = 0; i < CHAIN_MBR_SIZE; i++) s[i] = chain_mbr_code[i];
    for (int e = 0; e < 4; e++) s[446 + e * 16] = (e == (int)inst.t.part - 1) ? 0x80 : 0x00;   // exactly one active partition: ours
    s[510] = 0x55; s[511] = 0xAA;
    if (!blk_write(inst.t.pos, 0, s)) { inst.mbr_result = INST_MBR_KEPT; return; }
    u8 back[512];
    for (int i = 0; i < 512; i++) back[i] = 0;
    if (!blk_read(inst.t.pos, 0, back)) { inst.mbr_result = INST_MBR_KEPT; return; }
    for (int i = 0; i < 512; i++) if (back[i] != s[i]) { inst.mbr_result = INST_MBR_KEPT; return; }
    inst.mbr_result = INST_MBR_CHAIN;
}

/* The new root volume gets the licence texts the first-run setup shows (apps/oobe.h): /etc/LICENSE.TXT and /etc/LICENSE_KO.TXT of the system that is
 * running the installer. A text that is missing or unreadable is skipped. */
static inline void inst_copy_licenses(mwfs_vol_t *nv) {
    static const char *const names[] = { "LICENSE.TXT", "LICENSE_KO.TXT" };
    u32 etc = 0;
    if (vfs_layout_dir(nv, "etc", &etc) != MWFS_OK) return;
    for (int i = 0; i < 2; i++) {
        char path[40]; u32 pn = 0; path[0] = 0;
        append_str(path, &pn, sizeof path, "/etc/"); append_str(path, &pn, sizeof path, names[i]);
        vfs_node_t n;
        if (vfs_stat(path, &n) != MWFS_OK || n.type != MWFS_T_FILE) continue;
        u32 sz = vfs_size(&n);
        if (sz == 0 || sz > 98304u) continue;
        u8 *b = (u8 *)kmalloc(sz);
        if (!b) continue;
        u32 len = 0, aux = 0;
        if (vfs_read(path, b, sz, &len, &aux) == MWFS_OK && len == sz) mwfs_file_put(nv, etc, names[i], b, len, 0);
        kfree(b);
    }
}

/* Advances the job by up to `budget` sectors. Returns the phase afterwards. */
int inst_step(u32 budget) {
    u8 want[512], got[512];
    while (budget-- > 0) {
        if (inst.phase == INST_PHASE_WRITE) {
            u32 lba = inst_lba_for(inst.next);
            if (lba == 0 && !inst.formatted) {                            /* everything but the boot sector is down: now the filesystem */
                mwfs_vol_t v;
                mwfs_zero(&v, sizeof v);
                v.dev = inst.t.pos; v.base = inst.t.base + MW_ROOTFS_LBA; v.sectors = inst.root_sectors;
                int e = mwfs_mkfs(&v, "MINIWIN");
                if (e == MWFS_OK) e = vfs_make_root_layout(&v);
                if (e == MWFS_OK) inst_copy_licenses(&v);                      /* best effort: the first-run setup says so if they are missing */
                inst.fmt_err = e;
                if (e != MWFS_OK) { inst_fail(INST_ERR_FORMAT, MW_ROOTFS_LBA); return inst.phase; }
                inst.formatted = 1;
            }
            if (!inst_expected(lba, want)) { inst_fail(INST_ERR_READ_SOURCE, lba); return inst.phase; }
            if (!inst_target_write(lba, want)) { inst_fail(INST_ERR_WRITE, lba); return inst.phase; }
            if (++inst.next >= INST_COPY_SECTORS) { inst.phase = INST_PHASE_VERIFY; inst.next = 0; }
        } else if (inst.phase == INST_PHASE_VERIFY) {
            u32 lba = inst_lba_for(inst.next);
            if (!inst_expected(lba, want)) { inst_fail(INST_ERR_READ_SOURCE, lba); return inst.phase; }
            if (!inst_target_read(lba, got)) { inst_fail(INST_ERR_READ_TARGET, lba); return inst.phase; }
            for (int i = 0; i < 512; i++) if (want[i] != got[i]) { inst_fail(INST_ERR_VERIFY, lba); return inst.phase; }
            if (++inst.next >= INST_COPY_SECTORS) {
                mwfs_vol_t v;                                              /* and the new root filesystem must open and be clean-looking */
                mwfs_zero(&v, sizeof v);
                v.dev = inst.t.pos; v.base = inst.t.base + MW_ROOTFS_LBA; v.sectors = inst.root_sectors;
                if (mwfs_open(&v) != MWFS_OK) { inst_fail(INST_ERR_FORMAT, MW_ROOTFS_LBA); return inst.phase; }
                inst.phase = INST_PHASE_BOOTCODE; inst.next = 0;
            }
        } else if (inst.phase == INST_PHASE_BOOTCODE) {
            inst_bootcode();
            inst.phase = INST_PHASE_DONE;
        } else {
            break;
        }
    }
    return inst.phase;
}

void inst_probe(const st_target_t *t, inst_probe_t *out) {
    u8 s[512];
    out->readable = out->non_empty = out->has_mbr_sig = out->partitions = out->miniwin = 0;
    for (int i = 0; i < 512; i++) s[i] = 0;
    if (!blk_read(t->pos, t->base, s)) return;
    out->readable = 1;
    for (int i = 0; i < 512; i++) if (s[i]) { out->non_empty = 1; break; }
    out->has_mbr_sig = (s[510] == 0x55 && s[511] == 0xAA);
    out->miniwin = st_le32(s + ST_BOOT_FIELDS_OFF + 4) != 0 && out->has_mbr_sig;
    if (t->whole) { st_part_t list[8]; out->partitions = st_list_partitions(t->pos, list, 8); }
}

