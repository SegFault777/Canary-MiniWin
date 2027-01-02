/* SPDX-License-Identifier: GPL-3.0-only */
/* mw_pkg.h -- the .mwpkg installation package (SDK 4.1). tools/mwsetup.py makes it from a script; sdk/installer/setup.c installs it.
 *
 * All numbers are little-endian u32.
 *   header  "MWPK", version 1, total length, number of files, flags, license length,
 *           name[32] (the folder: /progs/<name>/), title[48], version text[16], publisher[48], main[48] (the program, relative to the folder)
 *   files   per file { path[48] (relative, "lib/x.slb"), offset, size, crc32 }
 *   then the license text and the files' bytes.
 *
 * A setup .mwp carries the same bytes between its program and its trailer, followed by { u32 length, "MWPO" }. */
#ifndef MW_PKG_H
#define MW_PKG_H

#define MW_PKG_MAGIC     0x4B50574Du        /* "MWPK" */
#define MW_PKG_OVERLAY   0x4F50574Du        /* "MWPO" */
#define MW_PKG_HEADER    216u
#define MW_PKG_ENTRY     60u
#define MW_PKG_FILES_MAX 64u
#define MW_PKG_DESKTOP   1u                 /* offer a desktop shortcut (ticked) */

typedef struct { const char *path; const unsigned char *data; unsigned int size; } mw_pkg_file_t;

static inline unsigned int mw_pkg_u32(const unsigned char *p) { return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24); }
static inline unsigned int mw_pkg_crc32(const unsigned char *p, unsigned int n) {
    unsigned int c = 0xFFFFFFFFu;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u))); }
    return ~c;
}
static inline const char *mw_pkg_name(const unsigned char *p)      { return (const char *)p + 24; }
static inline const char *mw_pkg_title(const unsigned char *p)     { return (const char *)p + 56; }
static inline const char *mw_pkg_version(const unsigned char *p)   { return (const char *)p + 104; }
static inline const char *mw_pkg_publisher(const unsigned char *p) { return (const char *)p + 120; }
static inline const char *mw_pkg_main(const unsigned char *p)      { return (const char *)p + 168; }
static inline unsigned int mw_pkg_count(const unsigned char *p)    { return mw_pkg_u32(p + 12); }

/* A relative path a package may write: parts of letters, digits, '_', '-', '.', none starting with '.', at most 27 characters each. */
static inline int mw_pkg_path_ok(const char *s, unsigned int cap) {
    unsigned int n = 0, part = 0;
    for (; n < cap && s[n]; n++) {
        char c = s[n];
        if (c == '/') { if (!part) return 0; part = 0; continue; }
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) return 0;
        if ((c == '.' && !part) || ++part > 27) return 0;
    }
    return n < cap && part != 0;
}

static inline void mw_pkg_file(const unsigned char *p, unsigned int i, mw_pkg_file_t *f) {
    const unsigned char *e = p + MW_PKG_HEADER + i * MW_PKG_ENTRY;
    f->path = (const char *)e; f->data = p + mw_pkg_u32(e + 48); f->size = mw_pkg_u32(e + 52);
}

/* 1 = the whole package is well formed and every file's checksum matches */
static inline int mw_pkg_check(const unsigned char *p, unsigned int len) {
    if (len < MW_PKG_HEADER || mw_pkg_u32(p) != MW_PKG_MAGIC || mw_pkg_u32(p + 4) != 1 || mw_pkg_u32(p + 8) != len) return 0;
    unsigned int n = mw_pkg_count(p), lic = mw_pkg_u32(p + 20);
    if (!n || n > MW_PKG_FILES_MAX || len - MW_PKG_HEADER < n * MW_PKG_ENTRY) return 0;
    unsigned int data = MW_PKG_HEADER + n * MW_PKG_ENTRY;
    if (lic > len - data) return 0;
    data += lic;
    if (p[55] || p[103] || p[119] || p[167] || p[215]) return 0;                      /* every text field ends */
    if (!mw_pkg_path_ok(mw_pkg_name(p), 28)) return 0;
    for (const char *s = mw_pkg_name(p); *s; s++) if (*s == '/' || *s == '.') return 0;
    if (!mw_pkg_path_ok(mw_pkg_main(p), 48)) return 0;
    for (unsigned int i = 0; i < n; i++) {
        const unsigned char *e = p + MW_PKG_HEADER + i * MW_PKG_ENTRY;
        unsigned int off = mw_pkg_u32(e + 48), size = mw_pkg_u32(e + 52);
        if (!mw_pkg_path_ok((const char *)e, 48) || off < data || off > len || size > len - off || mw_pkg_crc32(p + off, size) != mw_pkg_u32(e + 56)) return 0;
    }
    return 1;
}
#endif
