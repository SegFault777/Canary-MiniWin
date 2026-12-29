/* SPDX-License-Identifier: GPL-3.0-only */
/* trash.c -- see trash.h. The index is one line per item, "<name in /trash>\t<where it was>\n"; a lost or stale line costs only the way back, never the file. */
#include "fs/vfs/trash.h"

#define IDX_MAX 6144
static char idx[IDX_MAX];
static u32 idx_len;

static int t_len(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int t_low(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int t_prefix(const char *s, const char *p) { while (*p) if (t_low((u8)*s++) != t_low((u8)*p++)) return 0; return 1; }

int trash_under(const char *abs) { return t_prefix(abs, TRASH_DIR "/") && abs[sizeof TRASH_DIR]; }

static void idx_load(void) {
    u32 len = 0;
    int was = vfs_priv; vfs_priv = 1;
    if (vfs_read(TRASH_INDEX, (u8 *)idx, IDX_MAX - 1, &len, 0) != MWFS_OK) len = 0;
    vfs_priv = was;
    idx_len = len; idx[len] = 0;
}
static void idx_save(void) {
    int was = vfs_priv; vfs_priv = 1;
    if (idx_len) vfs_write(TRASH_INDEX, (const u8 *)idx, idx_len, 0); else vfs_rm(TRASH_INDEX);
    vfs_priv = was;
}
/* the line of `leaf`: its start, or -1. *end = past its newline, *path = where its path starts */
static int idx_find(const char *leaf, u32 *end, u32 *path) {
    u32 i = 0;
    while (i < idx_len) {
        u32 s = i, e = i, k = 0;
        while (e < idx_len && idx[e] != '\n') e++;
        while (leaf[k] && s + k < e && t_low((u8)idx[s + k]) == t_low((u8)leaf[k])) k++;
        if (!leaf[k] && s + k < e && idx[s + k] == '\t') { *end = e < idx_len ? e + 1 : e; *path = s + k + 1; return (int)s; }
        i = e + 1;
    }
    return -1;
}
static void idx_cut(u32 from, u32 to) {
    for (u32 i = to; i <= idx_len; i++) idx[from + i - to] = idx[i];
    idx_len -= to - from;
}
static void idx_drop(const char *leaf) {
    u32 end, path; int s;
    while ((s = idx_find(leaf, &end, &path)) >= 0) idx_cut((u32)s, end);
}
static void idx_add(const char *leaf, const char *from) {
    u32 need = (u32)(t_len(leaf) + t_len(from) + 2);
    while (idx_len && idx_len + need >= IDX_MAX) {                  /* full: the oldest record goes */
        u32 e = 0; while (e < idx_len && idx[e] != '\n') e++;
        idx_cut(0, e < idx_len ? e + 1 : e);
    }
    if (idx_len + need >= IDX_MAX) return;
    while (*leaf) idx[idx_len++] = *leaf++;
    idx[idx_len++] = '\t';
    while (*from) idx[idx_len++] = *from++;
    idx[idx_len++] = '\n'; idx[idx_len] = 0;
}

/* "<dir>/<name>", or "<dir>/<stem> (2).<ext>" and so on while the name is taken. `leaf` gets the last part. 0 = no free name / too long */
static int free_name(const char *dir, const char *name, char *out, char *leaf) {
    int n = t_len(name), dot = n;
    for (int i = n - 1; i > 0; i--) if (name[i] == '.') { dot = i; break; }
    for (int k = 1; k < 100; k++) {
        char num[8]; int nl = 0;
        if (k > 1) { num[nl++] = ' '; num[nl++] = '('; if (k >= 10) num[nl++] = (char)('0' + k / 10); num[nl++] = (char)('0' + k % 10); num[nl++] = ')'; }
        int ext = n - dot, stem = dot, l = 0;
        if (stem + nl + ext > MWFS_NAME_MAX) stem = MWFS_NAME_MAX - nl - ext;
        if (stem < 1) return 0;
        while (stem > 0 && stem < dot && ((u8)name[stem] & 0xC0) == 0x80) stem--;     /* never half a Hangul syllable */
        for (int i = 0; i < stem; i++) leaf[l++] = name[i];
        for (int i = 0; i < nl; i++) leaf[l++] = num[i];
        for (int i = dot; i < n; i++) leaf[l++] = name[i];
        leaf[l] = 0;
        int o = 0;
        for (const char *d = dir; *d && o < VFS_PATH_MAX - 1; d++) out[o++] = *d;
        if (o && out[o - 1] != '/' && o < VFS_PATH_MAX - 1) out[o++] = '/';
        if (o + l >= VFS_PATH_MAX) return 0;
        for (int i = 0; i <= l; i++) out[o + i] = leaf[i];
        vfs_node_t nd;
        if (vfs_stat(out, &nd) == MWFS_E_NOENT) return 1;
    }
    return 0;
}

int trash_put(const char *path) {
    char abs[VFS_PATH_MAX], to[VFS_PATH_MAX], leaf[MWFS_NAME_MAX + 1];
    int e = vfs_norm(path, abs, sizeof abs);
    if (e != MWFS_OK) return e;
    vfs_node_t n;
    e = vfs_stat(abs, &n);
    if (e != MWFS_OK) return e;
    if (n.is_mnt_dir || n.is_mountpoint || n.ino == MWFS_ROOT_INO) return MWFS_E_PERM;
    e = vfs_may_change(abs);
    if (e != MWFS_OK) return e;
    int l = t_len(abs);
    if (trash_under(abs) || (t_prefix(TRASH_DIR, abs) && (TRASH_DIR[l] == 0 || TRASH_DIR[l] == '/'))) return MWFS_E_PERM;   /* not the can itself, nor what is in it */
    if (n.vol != 0) return MWFS_E_XDEV;
    int was = vfs_priv; vfs_priv = 1;
    vfs_mkdir(TRASH_DIR);
    if (!free_name(TRASH_DIR, n.leaf, to, leaf)) e = MWFS_E_EXIST;
    else e = vfs_mv(abs, to);
    vfs_priv = was;
    if (e != MWFS_OK) return e;
    idx_load(); idx_drop(leaf); idx_add(leaf, abs); idx_save();
    return MWFS_OK;
}

int trash_restore(const char *leaf) {
    char from[VFS_PATH_MAX], orig[VFS_PATH_MAX], to[VFS_PATH_MAX], name[MWFS_NAME_MAX + 1], nl[MWFS_NAME_MAX + 1];
    u32 end, path;
    idx_load();
    if (idx_find(leaf, &end, &path) < 0) return MWFS_E_NOENT;
    u32 o = 0;
    while (path + o < idx_len && idx[path + o] != '\n' && o < VFS_PATH_MAX - 1) { orig[o] = idx[path + o]; o++; }
    orig[o] = 0;
    int slash = (int)o; while (slash > 0 && orig[slash] != '/') slash--;
    if (orig[0] != '/' || t_len(orig + slash + 1) > MWFS_NAME_MAX || !orig[slash + 1]) return MWFS_E_NAME;
    for (int i = 0; ; i++) { name[i] = orig[slash + 1 + i]; if (!name[i]) break; }
    int f = 0; for (const char *d = TRASH_DIR "/"; *d; d++) from[f++] = *d;
    for (const char *d = leaf; *d && f < VFS_PATH_MAX - 1; d++) from[f++] = *d;
    from[f] = 0;
    int was = vfs_priv; vfs_priv = 1;
    for (int i = 1; i <= slash; i++) if (orig[i] == '/') { orig[i] = 0; vfs_mkdir(orig); orig[i] = '/'; }   /* the folders it lived in, if they went too */
    orig[slash] = 0;
    int e = free_name(slash ? orig : "/", name, to, nl) ? vfs_mv(from, to) : MWFS_E_EXIST;
    vfs_priv = was;
    if (e != MWFS_OK) return e;
    idx_load(); idx_drop(leaf); idx_save();
    return MWFS_OK;
}

static int wipe(mwfs_vol_t *v, u32 dir, const char *name, int depth) {
    u32 ino; u8 type;
    int e = mwfs_dir_lookup(v, dir, name, &ino, &type);
    if (e != MWFS_OK) return e;
    if (type == MWFS_T_DIR) {
        if (depth > 24) return MWFS_E_PERM;
        mwfs_dirent_t d;
        while (mwfs_dir_nth(v, ino, 0, &d) == 1) { e = wipe(v, ino, d.name, depth + 1); if (e != MWFS_OK) return e; }
    }
    return mwfs_unlink(v, dir, name);
}

int trash_purge(const char *leaf) {
    vfs_node_t d;
    int e = vfs_stat(TRASH_DIR, &d);
    if (e != MWFS_OK) return e;
    char name[MWFS_NAME_MAX + 1]; int i = 0;                        /* `leaf` may point into a buffer the directory walk reuses */
    while (leaf[i] && i < MWFS_NAME_MAX) { name[i] = leaf[i]; i++; }
    name[i] = 0;
    e = wipe(&vfs_vols[d.vol], d.ino, name, 0);
    if (e != MWFS_OK) return e;
    idx_load(); idx_drop(name); idx_save();
    return MWFS_OK;
}

int trash_is_empty(void) {
    vfs_node_t d; mwfs_dirent_t e;
    return vfs_stat(TRASH_DIR, &d) != MWFS_OK || mwfs_dir_nth(&vfs_vols[d.vol], d.ino, 0, &e) != 1;
}

int trash_empty(void) {
    vfs_node_t d; mwfs_dirent_t e;
    if (vfs_stat(TRASH_DIR, &d) != MWFS_OK) return MWFS_OK;
    while (mwfs_dir_nth(&vfs_vols[d.vol], d.ino, 0, &e) == 1) { int r = trash_purge(e.name); if (r != MWFS_OK) return r; }
    idx_len = 0; idx[0] = 0; idx_save();
    return MWFS_OK;
}
