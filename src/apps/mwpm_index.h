/* SPDX-License-Identifier: GPL-3.0-only */
/* mwpm_index.h -- reads the index.json of a MiniWin package repository (1.1-alpha-15-ad). Pure code: no kernel, so tools/test/run_host_mwpm.sh runs it
 * with AddressSanitizer on hostile input. The text comes from the network: nothing in it is trusted. */
#ifndef MWPM_INDEX_H
#define MWPM_INDEX_H
#include "kernel/types.h"

#define MWPM_INDEX_MAX (64u * 1024u)        /* a larger index is refused */

typedef struct {
    char name[32], version[16], title[32], description[121], author[61], license[41], keywords[96], path[96], sha256[65], file[32], deps[96];        /* keywords, deps: names separated by spaces */
    u32 size;
} mwpm_pkg_t;

/* Calls cb for every package that has a valid name, version and path (cb may be 0). Returns how many there were, or -1 when the text is not a
 * well formed index of schema 1. A value too long for its field is cut; bytes outside printable ASCII become '?'. */
int mwpm_index_each(const char *json, u32 len, void (*cb)(const mwpm_pkg_t *p, void *ctx), void *ctx);
/* A package name: a-z, 0-9 and '-', not starting with '-', 1..31 characters. */
int mwpm_name_ok(const char *s);
/* A program file name an index may ask for: A-Z, 0-9, '_' and '-', ending in ".mwp", at most 30 characters. */
int mwpm_file_ok(const char *s);
/* 1 when version a is higher than b (MAJOR.MINOR.PATCH; a missing or odd part counts as 0). */
int mwpm_newer(const char *a, const char *b);
/* 1 when `word` occurs in the name, title, description or keywords (ASCII case does not matter; an empty word matches everything). */
int mwpm_match(const mwpm_pkg_t *p, const char *word);

#endif
