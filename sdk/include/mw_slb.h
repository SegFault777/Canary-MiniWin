/* SPDX-License-Identifier: GPL-3.0-only */
/* mw_slb.h -- shared libraries (.slb), SDK 4.0. A library is code and data in one file that several programs can use; each program loads its own
 * copy into its own memory (the FILE is shared, not the RAM). Built by tools/build_slb.sh; loaded here, in the program, with no help from the kernel:
 *
 *     mw_lib_t m;
 *     if (mw_lib_open(&m, "mathlib.slb")) { int (*add)(int, int) = mw_lib_sym(&m, "add"); ... mw_lib_close(&m); }
 *
 * mw_lib_open() looks in the program's folder (sys.app_dir), then its lib/ folder, then /lib. A library's globals are its program's own. A library
 * has no `sys` of its own: hand it &sys, or what it needs, as arguments.
 *
 * The file (all little-endian u32): "MSLB", version 1, image_size, mem_size, nreloc, nexport; the image (linked at 0); nreloc offsets of 32-bit
 * words that get the load address added; nexport records of { char name[28]; u32 offset }. */
#ifndef MW_SLB_H
#define MW_SLB_H

#define MW_SLB_MAGIC   0x424C534Du            /* "MSLB" */
#define MW_SLB_HEADER  24u
#define MW_SLB_NAME    28u
#define MW_SLB_MAX     0x40000u               /* 256 KB, file or memory */

typedef struct { unsigned char *mem; unsigned int mem_size, nexport; } mw_lib_t;

static inline unsigned int mw_slb_u32(const unsigned char *p) { return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24); }

/* The bytes of memory a checked library needs (image, zeroed globals and its export table); 0 = the file is not a library or is damaged. */
static inline unsigned int mw_slb_need(const unsigned char *f, unsigned int len) {
    if (len < MW_SLB_HEADER || len > MW_SLB_MAX || mw_slb_u32(f) != MW_SLB_MAGIC || mw_slb_u32(f + 4) != 1) return 0;
    unsigned int img = mw_slb_u32(f + 8), mem = mw_slb_u32(f + 12), nrel = mw_slb_u32(f + 16), nexp = mw_slb_u32(f + 20);
    if (img > MW_SLB_MAX || mem > MW_SLB_MAX || mem < img || nrel > MW_SLB_MAX / 4 || nexp > 512) return 0;
    if (len != MW_SLB_HEADER + img + nrel * 4 + nexp * (MW_SLB_NAME + 4)) return 0;
    const unsigned char *rel = f + MW_SLB_HEADER + img, *exp = rel + nrel * 4;
    for (unsigned int i = 0; i < nrel; i++) { unsigned int at = mw_slb_u32(rel + 4 * i); if (img < 4 || at > img - 4) return 0; }
    for (unsigned int i = 0; i < nexp; i++) {
        const unsigned char *e = exp + i * (MW_SLB_NAME + 4);
        if (e[MW_SLB_NAME - 1] || mw_slb_u32(e + MW_SLB_NAME) >= mem) return 0;
    }
    return ((mem + 15u) & ~15u) + nexp * (MW_SLB_NAME + 4) + 16u;
}

/* Puts the library at `mem` (mw_slb_need() bytes, ZEROED), relocated. */
static inline void mw_slb_place(mw_lib_t *lib, const unsigned char *f, unsigned char *mem) {
    unsigned int img = mw_slb_u32(f + 8), msize = mw_slb_u32(f + 12), nrel = mw_slb_u32(f + 16), nexp = mw_slb_u32(f + 20);
    const unsigned char *image = f + MW_SLB_HEADER, *rel = image + img, *exp = rel + nrel * 4;
    for (unsigned int i = 0; i < img; i++) mem[i] = image[i];
    for (unsigned int i = 0; i < nrel; i++) {
        unsigned int at = mw_slb_u32(rel + 4 * i), v = mw_slb_u32(mem + at) + (unsigned int)(unsigned long)mem;
        mem[at] = (unsigned char)v; mem[at + 1] = (unsigned char)(v >> 8); mem[at + 2] = (unsigned char)(v >> 16); mem[at + 3] = (unsigned char)(v >> 24);
    }
    unsigned char *table = mem + ((msize + 15u) & ~15u);
    for (unsigned int i = 0; i < nexp * (MW_SLB_NAME + 4); i++) table[i] = exp[i];
    lib->mem = mem; lib->mem_size = msize; lib->nexport = nexp;
}

/* The address of an exported function or variable, or 0. */
static inline void *mw_lib_sym(const mw_lib_t *lib, const char *name) {
    const unsigned char *t = lib->mem + ((lib->mem_size + 15u) & ~15u);
    for (unsigned int i = 0; i < lib->nexport; i++, t += MW_SLB_NAME + 4) {
        unsigned int k = 0;
        while (k < MW_SLB_NAME && name[k] && t[k] == (unsigned char)name[k]) k++;
        if (k < MW_SLB_NAME && !name[k] && !t[k]) return lib->mem + mw_slb_u32(t + MW_SLB_NAME);
    }
    return 0;
}

#ifdef MW_API_H_SYS                            /* with miniwin.h: the part that reads files */
static inline int mw_lib_load_file(mw_lib_t *lib, const char *path) {
    int size = sys.file_size(path);
    if (size < (int)MW_SLB_HEADER || size > (int)MW_SLB_MAX) return 0;
    unsigned char *f = (unsigned char *)sys.mem_alloc((unsigned int)size);
    if (!f) return 0;
    unsigned int need = sys.file_read(path, f, (unsigned int)size) == size ? mw_slb_need(f, (unsigned int)size) : 0;
    unsigned char *mem = need ? (unsigned char *)sys.mem_alloc(need) : 0;
    if (mem) mw_slb_place(lib, f, mem);
    sys.mem_free(f);
    return mem != 0;
}
static inline int mw_lib_open(mw_lib_t *lib, const char *name) {
    const char *dir[3] = { sys.app_dir, sys.app_dir, "/lib" };
    const char *sub[3] = { "/", "/lib/", "/" };
    lib->mem = 0; lib->nexport = 0; lib->mem_size = 0;
    if (sys.abi_version < 5) return 0;                 /* sys.app_dir: API v5 */
    for (int i = 0; i < 3; i++) {
        char path[96]; unsigned int n = 0;
        const char *part[3] = { dir[i], sub[i], name };
        for (int p = 0; p < 3; p++) for (const char *s = part[p]; *s && n < sizeof path - 1; s++) path[n++] = *s;
        path[n] = 0;
        if (mw_lib_load_file(lib, path)) return 1;
    }
    return 0;
}
static inline void mw_lib_close(mw_lib_t *lib) { if (lib->mem) sys.mem_free(lib->mem); lib->mem = 0; lib->nexport = 0; }
#endif

#endif
