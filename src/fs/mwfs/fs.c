/* SPDX-License-Identifier: GPL-3.0-only */
/* fs.c -- the definitions of fs/mwfs/fs.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "fs/mwfs/fs.h"
#include "drivers/storage/blk.h"
#include "fs/mwfs/mwfs.h"
#include "kernel/types.h"

fs_doc_tab_s fs_doc_tab[FS_MAX_FILES];

char fs_doc_names[FS_MAX_FILES][FS_NAME_MAXLEN + 1];          /* the name of a used slot, or a name reserved for a save in progress */

const char *fs_doc_name(int slot) {
    return (slot >= 0 && slot < FS_MAX_FILES && fs_doc_names[slot][0]) ? fs_doc_names[slot] : "DOC.txt";
}

/* Re-reads /docs into the slot index. Slots keep their number as long as their file keeps its name; new files take free slots. */
void fs_rescan_docs(void) {
    mwfs_vol_t *v = fs_root();
    u8 seen[FS_MAX_FILES];
    for (int i = 0; i < FS_MAX_FILES; i++) seen[i] = 0;
    u32 dino;
    if (v && fs_dir_ino("docs", &dino)) {
        mwfs_dirent_t e;
        for (u32 idx = 0; mwfs_dir_nth(v, dino, idx, &e) == 1; idx++) {
            if (e.type != MWFS_T_FILE) continue;
            int slot = -1;
            for (int i = 0; i < FS_MAX_FILES; i++) if (fs_doc_names[i][0] && mwfs_name_eq(fs_doc_names[i], e.name)) { slot = i; break; }
            if (slot < 0) for (int i = 0; i < FS_MAX_FILES; i++) if (!fs_doc_names[i][0]) { slot = i; break; }
            if (slot < 0) continue;                                    /* more documents than the index holds */
            mwfs_ino_t t;
            fs_strcpy_fixed(fs_doc_names[slot], e.name, sizeof fs_doc_names[slot]);
            fs_doc_tab[slot].used = 1; fs_doc_tab[slot].ino = e.ino;
            fs_doc_tab[slot].len = mwfs_ino_get(v, e.ino, &t) ? t.size : 0;
            seen[slot] = 1;
        }
    }
    for (int i = 0; i < FS_MAX_FILES; i++) if (fs_doc_tab[i].used && !seen[i]) { fs_doc_tab[i].used = 0; fs_doc_names[i][0] = 0; }
}

/* A free slot with a fresh default name reserved in it (DOC.txt, DOC (1).txt, DOC (2).txt, ...), or -1. */
int fs_find_empty_slot(void) {
    mwfs_vol_t *v = fs_root();
    u32 dino;
    if (!v || !fs_dir_ino("docs", &dino)) return -1;
    int slot = -1;
    for (int i = 0; i < FS_MAX_FILES; i++) if (!fs_doc_names[i][0]) { slot = i; break; }
    if (slot < 0) return -1;
    for (int n = 1; n < 1000; n++) {
        char name[32]; int k = 0;
        const char *base = "DOC";
        while (*base) name[k++] = *base++;
        if (n > 1) { name[k++] = ' '; name[k++] = '('; char d[6]; int dl = 0, x = n - 1; while (x) { d[dl++] = (char)('0' + x % 10); x /= 10; } while (dl) name[k++] = d[--dl]; name[k++] = ')'; }
        const char *ext = ".txt"; while (*ext) name[k++] = *ext++;
        name[k] = 0;
        int taken = 0;
        for (int i = 0; i < FS_MAX_FILES; i++) if (fs_doc_names[i][0] && mwfs_name_eq(fs_doc_names[i], name)) { taken = 1; break; }
        if (!taken && mwfs_dir_lookup(v, dino, name, 0, 0) == MWFS_E_NOENT) {
            fs_strcpy_fixed(fs_doc_names[slot], name, sizeof fs_doc_names[slot]);
            fs_doc_tab[slot].used = 0;
            return slot;
        }
    }
    return -1;
}

int fs_store_named(int slot, const char *name, const char *data, u32 len) {
    mwfs_vol_t *v = fs_root();
    u32 dino;
    if (!v || slot < 0 || slot >= FS_MAX_FILES || len > FS_MAX_FILE_BYTES || !fs_dir_ino("docs", &dino)) return 0;
    if (mwfs_file_put(v, dino, name, (const u8 *)data, len, 0) != MWFS_OK) return 0;
    u32 ino = 0;
    mwfs_dir_lookup(v, dino, name, &ino, 0);
    if (fs_doc_tab[slot].used && !mwfs_name_eq(fs_doc_names[slot], name)) mwfs_unlink(v, dino, fs_doc_names[slot]);    /* Save As: the old name goes */
    for (int i = 0; i < FS_MAX_FILES; i++) if (i != slot && fs_doc_names[i][0] && mwfs_name_eq(fs_doc_names[i], name)) { fs_doc_tab[i].used = 0; fs_doc_names[i][0] = 0; }
    fs_strcpy_fixed(fs_doc_names[slot], name, sizeof fs_doc_names[slot]);
    fs_doc_tab[slot].used = 1; fs_doc_tab[slot].ino = ino; fs_doc_tab[slot].len = len;
    return 1;
}

prog_tab_s prog_tab[PROG_MAX_SLOTS];

char prog_names[PROG_MAX_SLOTS][PROG_NAME_MAXLEN + 1];

/* Puts the program file `ino` into the slot table under `name` (the slot it had, else a free one). */
static void prog_list(mwfs_vol_t *v, const char *name, u32 ino, u8 *seen) {
    int n = 0; while (name[n]) n++;
    if (n > PROG_NAME_MAXLEN) return;
    int slot = -1;
    for (int i = 0; i < PROG_MAX_SLOTS; i++) if (prog_names[i][0] && mwfs_name_eq(prog_names[i], name)) { slot = i; break; }
    if (slot < 0) for (int i = 0; i < PROG_MAX_SLOTS; i++) if (!prog_names[i][0]) { slot = i; break; }
    if (slot < 0) return;
    mwfs_ino_t t;
    if (!mwfs_ino_get(v, ino, &t)) return;
    fs_strcpy_fixed(prog_names[slot], name, sizeof prog_names[slot]);
    prog_tab[slot].used = 1; prog_tab[slot].ino = ino; prog_tab[slot].len = t.size; prog_tab[slot].entry = t.aux;
    seen[slot] = 1;
}

/* /progs/X.mwp is the program "X.mwp"; a folder /progs/<package>/ made by mwpm is the program "<package>", its first .mwp file (1.1-alpha-15-ae). */
void fs_rescan_progs(void) {
    mwfs_vol_t *v = fs_root();
    u8 seen[PROG_MAX_SLOTS];
    for (int i = 0; i < PROG_MAX_SLOTS; i++) seen[i] = 0;
    u32 dino;
    if (v && fs_dir_ino("progs", &dino)) {
        mwfs_dirent_t e, f;
        for (u32 idx = 0; mwfs_dir_nth(v, dino, idx, &e) == 1; idx++) {
            if (e.type == MWFS_T_FILE) prog_list(v, e.name, e.ino, seen);
            else if (e.type == MWFS_T_DIR) {
                /* a program's folder (/progs/<name>/): <name>.mwp is the program and is listed under the file's name; without one, the first
                 * .mwp is, under the folder's name. Whatever else is in the folder is the program's own. */
                u32 first = 0;
                int own = 0;
                for (u32 k = 0; !own && mwfs_dir_nth(v, e.ino, k, &f) == 1; k++) {
                    int n = 0; while (f.name[n]) n++;
                    if (f.type != MWFS_T_FILE || n <= 4 || !mwfs_name_eq(f.name + n - 4, ".mwp")) continue;
                    if (!first) first = f.ino;
                    f.name[n - 4] = 0;
                    if (mwfs_name_eq(f.name, e.name)) { f.name[n - 4] = '.'; prog_list(v, f.name, f.ino, seen); own = 1; }
                }
                if (!own && first) prog_list(v, e.name, first, seen);
            }
        }
    }
    for (int i = 0; i < PROG_MAX_SLOTS; i++) if (prog_tab[i].used && !seen[i]) { prog_tab[i].used = 0; prog_names[i][0] = 0; }
}

static inline int icon_check_slot(int slot, char *out_name) {
    if (slot < 0 || slot >= ICON_MAX_SLOTS) return 0;
    u8 header[512];
    for (int z = 0; z < 512; z++) header[z] = 0;
    /* See prog_check_slot()'s own comment above on why this is a hand-
     * written zeroing loop and not `u8 header[512] = {0};` -- same
     * kernel, same miscompile, same fix, applied here on the same
     * general principle even though this function wasn't the one
     * caught misbehaving. */
    if (!ata_read_sector(icon_slot_header_lba(slot), header)) return 0;
    u32 magic = *(u32*)(header + 0);
    if (magic != ICON_MAGIC) return 0;
    if (out_name) fs_strcpy_fixed(out_name, (const char*)(header + 4), ICON_NAME_MAXLEN);
    return 1;
}

/* Reads one icon's pixel data into `dst`, which must be exactly
 * ICON_32_BYTES (for want_32=1) or ICON_16_BYTES (want_32=0) long.
 * Pixel format is 4 bytes/pixel, row-major, top-to-bottom, left-to-
 * right, in the same R,G,B,A byte order the source PNGs used (see
 * tools/install_icons.py) -- not yet matched up against whatever byte
 * order src/drivers/console/vga.h's COL_* truecolor constants use internally, which
 * is exactly the kind of detail the eventual blit function (not
 * written yet) will need to get right; this function just hands back
 * the bytes as stored. Returns 1 on success, 0 if the slot's empty or
 * the read failed. */
int icon_load_slot(int slot, int want_32, u8 *dst) {
    char name[ICON_NAME_MAXLEN];
    if (!icon_check_slot(slot, name)) return 0;

    u32 base_lba = want_32 ? icon_slot_32_lba(slot) : icon_slot_16_lba(slot);
    int sectors = want_32 ? 8 : 2;
    for (int s = 0; s < sectors; s++) {
        u8 sector[512];
        if (!ata_read_sector(base_lba + s, sector)) return 0;
        for (int i = 0; i < 512; i++) dst[s * 512 + i] = sector[i];
    }
    return 1;
}

/* Looks an icon up by name (case-sensitive, exact match against
 * whatever tools/install_icons.py wrote -- see that script for the
 * naming convention, e.g. "NOTEPAD", "SETTING", "WEB", "TRASHCAN",
 * "FOLDER", "PYTHON_CODE"). Returns -1 if nothing by that name was
 * ever installed. */
int icon_find_by_name(const char *name) {
    for (int i = 0; i < ICON_MAX_SLOTS; i++) {
        char existing[ICON_NAME_MAXLEN];
        if (!icon_check_slot(i, existing)) continue;
        int match = 1;
        for (int j = 0; ; j++) {
            if (existing[j] != name[j]) { match = 0; break; }
            if (existing[j] == 0) break;
        }
        if (match) return i;
    }
    return -1;
}

