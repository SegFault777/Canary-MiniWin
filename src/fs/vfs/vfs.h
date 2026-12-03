/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef VFS_H
#define VFS_H
#include "kernel/types.h"
#include "fs/mwfs/mwfs.h"

/* vfs.h -- the one namespace on top of the volumes: "/" is the root volume (the MWFS the running system lives on) and
 * "/mnt/<id>" is any other mounted volume (ide200, sata101, ...). Paths are absolute ("/docs/NOTE.TXT") or relative to the
 * terminal's current directory, may use "." and "..", and are case-insensitive like the DOS names they imitate.
 * Directories nest as deep as the path buffer allows (VFS_PATH_MAX characters).
 *
 * "/mnt" is a real directory on the root volume that stays empty; what `ls /mnt` shows are the mount points, which exist
 * only in the table below (they are gone after a reboot: mounting is a choice, not a setting). */

#define VFS_PATH_MAX 96
#define VFS_MAX_VOLS 6                                  /* the root volume + up to 5 mounted ones */

extern mwfs_vol_t vfs_vols[VFS_MAX_VOLS];
extern int  vfs_root_err;
extern char vfs_cwd[VFS_PATH_MAX];
extern u32  vfs_mnt_ino;
extern int  vfs_priv;

/* 1 = this canonical absolute path is protected: "/" itself, a top-level entry, or anything inside a system directory. */
int vfs_is_sys_path(const char *abs);

static inline int vfs_is_root_ok(void) { return vfs_root_err == MWFS_OK; }

/* ---------------------------------------------------------------- paths */
/* Turns `in` (absolute, or relative to the current directory) into a canonical absolute path in out (no ".", "..", doubled
 * or trailing slashes). MWFS_E_NAME if a component is too long or the result does not fit. */
int vfs_norm(const char *in, char *out, int outmax);

static inline mwfs_vol_t *vfs_find_mount(const char *id) {
    for (int i = 1; i < VFS_MAX_VOLS; i++) if (vfs_vols[i].used && mwfs_name_eq(vfs_vols[i].id, id)) return &vfs_vols[i];
    return 0;
}

typedef struct {
    int  vol;                    /* index into vfs_vols[] */
    u32  ino;                    /* 0 if the path does not exist */
    u8   type;
    int  pvol; u32 pino;         /* the directory that holds (or would hold) it */
    char leaf[MWFS_NAME_MAX + 1];
    int  exists;
    int  is_mnt_dir;             /* the path is exactly /mnt */
    int  is_mountpoint;          /* the path is /mnt/<id> */
} vfs_node_t;

/* Resolves a CANONICAL absolute path. All components but the last must exist; the last may be missing (exists = 0, and
 * pvol/pino/leaf say where it would go -- what mkdir and file creation need). */
int vfs_resolve(const char *abs, vfs_node_t *n);
static inline int vfs_lookup(const char *path, vfs_node_t *n) {
    char abs[VFS_PATH_MAX];
    int e = vfs_norm(path, abs, sizeof abs);
    return e != MWFS_OK ? e : vfs_resolve(abs, n);
}

/* ---------------------------------------------------------------- operations */
static inline int vfs_stat(const char *path, vfs_node_t *n) {
    int e = vfs_lookup(path, n);
    if (e != MWFS_OK) return e;
    return n->exists ? MWFS_OK : MWFS_E_NOENT;
}
static inline u32 vfs_size(const vfs_node_t *n) {
    mwfs_ino_t t;
    return (n->ino && mwfs_ino_get(&vfs_vols[n->vol], n->ino, &t)) ? t.size : 0;
}

/* The idx-th entry of a directory: for /mnt, the mount table; otherwise the directory itself. 1 = filled in, 0 = end, <0 = error. */
int vfs_ls_nth(const vfs_node_t *dir, u32 idx, mwfs_dirent_t *out);

/* The whole directory in one pass (see mwfs_dir_each); for /mnt it walks the mount table like vfs_ls_nth does. */
int vfs_ls_each(const vfs_node_t *dir, mwfs_dirent_fn fn, void *ctx);

/* MWFS_OK if the caller may create, change or remove `path` (relative paths count from the current directory). */
static inline int vfs_may_change(const char *path) {
    if (vfs_priv) return MWFS_OK;
    char abs[VFS_PATH_MAX];
    int e = vfs_norm(path, abs, sizeof abs);
    if (e != MWFS_OK) return e;
    return vfs_is_sys_path(abs) ? MWFS_E_RO : MWFS_OK;
}
static inline int vfs_mkdir(const char *path) {
    vfs_node_t n;
    int e = vfs_may_change(path);
    if (e != MWFS_OK) return e;
    e = vfs_lookup(path, &n);
    if (e != MWFS_OK) return e;
    if (n.exists) return MWFS_E_EXIST;
    if (n.pvol == 0 && n.pino == vfs_mnt_ino && vfs_mnt_ino) return MWFS_E_PERM;     /* mount points are made by `part mount` */
    return mwfs_mkdir(&vfs_vols[n.pvol], n.pino, n.leaf, 0);
}
static inline int vfs_write(const char *path, const u8 *data, u32 len, u32 aux) {
    vfs_node_t n;
    int e = vfs_may_change(path);
    if (e != MWFS_OK) return e;
    e = vfs_lookup(path, &n);
    if (e != MWFS_OK) return e;
    if (n.exists && n.type == MWFS_T_DIR) return MWFS_E_ISDIR;
    if (n.pvol == 0 && n.pino == vfs_mnt_ino && vfs_mnt_ino) return MWFS_E_PERM;
    return mwfs_file_put(&vfs_vols[n.pvol], n.pino, n.leaf, data, len, aux);
}
static inline int vfs_read(const char *path, u8 *dst, u32 max, u32 *len, u32 *aux) {
    vfs_node_t n;
    int e = vfs_stat(path, &n);
    if (e != MWFS_OK) return e;
    if (n.type != MWFS_T_FILE) return MWFS_E_ISDIR;
    if (aux) { mwfs_ino_t t; if (mwfs_ino_get(&vfs_vols[n.vol], n.ino, &t)) *aux = t.aux; }
    return mwfs_file_get(&vfs_vols[n.vol], n.ino, dst, max, len);
}
static inline int vfs_rm(const char *path) {
    vfs_node_t n;
    int e = vfs_stat(path, &n);
    if (e != MWFS_OK) return e;
    e = vfs_may_change(path);
    if (e != MWFS_OK) return e;
    if (n.is_mnt_dir || n.is_mountpoint || n.ino == MWFS_ROOT_INO) return MWFS_E_PERM;     /* "/", "/mnt" and the mounts: part unmount is the way */
    return mwfs_unlink(&vfs_vols[n.pvol], n.pino, n.leaf);
}
int vfs_cp(const char *from, const char *to);
int vfs_mv(const char *from, const char *to);

/* `cd`: the target must be an existing directory. Mount points and "/mnt" count. */
int vfs_chdir(const char *path);

/* ---------------------------------------------------------------- mounting */
/* Opens the MWFS at dev/base (region = how many sectors there are from base) and enters it in the table as `id`. */
int vfs_mount_region(const char *id, int dev, u32 base, u32 region, int *slot_out);
int vfs_unmount(const char *id);

/* The standard directory tree of a root volume (tools/mwfs.py's default --dirs is the same list; a name with a '/' lies inside the one before it):
 *   /boot /dev /etc /bin /lib /sys /proc   system: boot files, devices, settings (ROOT.PWD), programs, libraries, kernel info -- root only
 *   /var                                    logs, caches, state -- root only
 *   /mnt                                    where the other volumes are mounted (kept empty, `part mount` fills the list)
 *   /tmp                                    scratch files
 *   /home/docs /home/dwns /home/start       documents, downloads, the Start Menu's shortcuts
 *   /progs                                  the programs of the OS (the desktop and the Start Menu list them)
 * /boot /dev /sys /proc /bin /lib /var are empty for now: they are where boot files, device nodes, kernel information and shared code will live. */
extern const char *const vfs_root_dirs[14];

/* Finds or creates the directory `path` ("home/docs", no leading slash) on volume v, parents too; its inode goes to *ino. */
int vfs_layout_dir(mwfs_vol_t *v, const char *path, u32 *ino);
static inline int vfs_make_root_layout(mwfs_vol_t *v) {
    for (unsigned i = 0; i < sizeof vfs_root_dirs / sizeof *vfs_root_dirs; i++) {
        int e = vfs_layout_dir(v, vfs_root_dirs[i], 0);
        if (e != MWFS_OK) return e;
    }
    return MWFS_OK;
}

/* Mounts the root volume found at dev/base (region sectors long). Missing standard directories are re-created. */
int vfs_mount_root(int dev, u32 base, u32 region);
#endif
