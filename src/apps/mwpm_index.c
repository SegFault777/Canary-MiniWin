/* SPDX-License-Identifier: GPL-3.0-only */
/* mwpm_index.c -- see mwpm_index.h. A small recursive-descent reader: unknown keys are skipped whole, nesting is limited. */
#include "apps/mwpm_index.h"

typedef struct { const char *p, *end; int bad; } rd_t;

static void ws(rd_t *r) { while (r->p < r->end && (*r->p == ' ' || *r->p == '\n' || *r->p == '\r' || *r->p == '\t')) r->p++; }
static int eat(rd_t *r, char c) { ws(r); if (r->p < r->end && *r->p == c) { r->p++; return 1; } return 0; }

/* A string; out (cap > 0) gets the text, or 0 to skip it. Appends at *at when at is given (lists of keywords). */
static int str(rd_t *r, char *out, u32 cap, u32 *at) {
    u32 n = at ? *at : 0;
    if (!eat(r, '"')) { r->bad = 1; return 0; }
    while (r->p < r->end && *r->p != '"') {
        u8 c = (u8)*r->p++;
        if (c == '\\') {
            if (r->p >= r->end) break;
            c = (u8)*r->p++;
            if (c == 'u') { for (int i = 0; i < 4 && r->p < r->end; i++) r->p++; c = '?'; }
            else if (c == 'n' || c == 't' || c == 'r' || c == 'b' || c == 'f') c = ' ';
        }
        if (c < 32 || c > 126) c = '?';
        if (out && n + 1 < cap) out[n++] = (char)c;
    }
    if (r->p >= r->end) { r->bad = 1; return 0; }
    r->p++;
    if (out && cap) out[n < cap ? n : cap - 1] = 0;
    if (at) *at = n;
    return 1;
}

static void skip(rd_t *r, int depth) {
    ws(r);
    if (r->bad || depth > 8 || r->p >= r->end) { r->bad = 1; return; }
    char c = *r->p;
    if (c == '"') { str(r, 0, 0, 0); return; }
    if (c == '{' || c == '[') {
        char close = c == '{' ? '}' : ']';
        r->p++;
        if (eat(r, close)) return;
        do {
            if (c == '{') { if (!str(r, 0, 0, 0) || !eat(r, ':')) { r->bad = 1; return; } }
            skip(r, depth + 1);
        } while (!r->bad && eat(r, ','));
        if (!eat(r, close)) r->bad = 1;
        return;
    }
    const char *s = r->p;                                  /* a number, true, false, null */
    while (r->p < r->end && ((*r->p >= '0' && *r->p <= '9') || (*r->p >= 'a' && *r->p <= 'z') || *r->p == '-' || *r->p == '+' || *r->p == '.' || *r->p == 'E')) r->p++;
    if (r->p == s) r->bad = 1;
}

static int same(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

static u32 number(rd_t *r) {
    ws(r);
    u32 v = 0; const char *s = r->p;
    while (r->p < r->end && *r->p >= '0' && *r->p <= '9') { if (v > 100000000u) r->bad = 1; else v = v * 10 + (u32)(*r->p - '0'); r->p++; }
    if (r->p == s) r->bad = 1;
    return v;
}

int mwpm_name_ok(const char *s) {
    u32 n = 0;
    for (; s[n]; n++) if (!((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= '0' && s[n] <= '9') || (s[n] == '-' && n))) return 0;
    return n >= 1 && n <= 31;
}

int mwpm_file_ok(const char *s) {
    u32 n = 0;
    while (s[n]) n++;
    if (n < 5 || n > 30 || s[n - 4] != '.' || (s[n - 3] | 32) != 'm' || (s[n - 2] | 32) != 'w' || (s[n - 1] | 32) != 'p') return 0;
    for (u32 i = 0; i + 4 < n; i++) if (!((s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_' || s[i] == '-')) return 0;
    return 1;
}

int mwpm_extra_ok(const char *s) {
    u32 n = 0, part = 0, slashes = 0;
    for (; s[n]; n++) {
        char ch = s[n];
        if (n >= 47) return 0;
        if (ch == '/') { if (!part || ++slashes > 1) return 0; part = 0; continue; }
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.')) return 0;
        if ((ch == '.' && !part) || ++part > 27) return 0;
    }
    if (!part) return 0;
    return !(n >= 4 && s[n - 4] == '.' && (s[n - 3] | 32) == 'm' && (s[n - 2] | 32) == 'w' && (s[n - 1] | 32) == 'p');
}

/* "dist/<...>": relative, no "..", nothing that a URL or a path would read differently */
static int path_ok(const char *s) {
    if (!(s[0] == 'd' && s[1] == 'i' && s[2] == 's' && s[3] == 't' && s[4] == '/')) return 0;
    for (u32 i = 0; s[i]; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '/')) return 0;
        if (c == '.' && s[i + 1] == '.') return 0;
    }
    return 1;
}

/* The rest of a list of strings (after '['), joined with spaces. */
static void names(rd_t *r, char *out, u32 cap) {
    u32 at = 0;
    if (eat(r, ']')) return;
    do {
        if (at && at + 1 < cap) out[at++] = ' ';
        str(r, out, cap, &at);
    } while (!r->bad && eat(r, ','));
    if (!eat(r, ']')) r->bad = 1;
}

/* The rest of "files" (after '['): objects of name, size, sha256. */
static void files(rd_t *r, mwpm_pkg_t *k) {
    int n = 0, bad = 0;
    if (eat(r, ']')) return;
    do {
        mwpm_file_t f;
        for (u32 i = 0; i < sizeof f; i++) ((u8 *)&f)[i] = 0;
        if (!eat(r, '{')) { r->bad = 1; return; }
        if (!eat(r, '}')) {
            do {
                char key[16];
                if (!str(r, key, sizeof key, 0) || !eat(r, ':')) { r->bad = 1; return; }
                if (same(key, "name")) str(r, f.name, sizeof f.name, 0);
                else if (same(key, "sha256")) str(r, f.sha256, sizeof f.sha256, 0);
                else if (same(key, "size")) f.size = number(r);
                else skip(r, 4);
            } while (!r->bad && eat(r, ','));
            if (!eat(r, '}')) { r->bad = 1; return; }
        }
        if (n >= MWPM_FILES_MAX || !mwpm_extra_ok(f.name) || !f.size) bad = 1; else k->files[n++] = f;
    } while (!r->bad && eat(r, ','));
    if (!eat(r, ']')) r->bad = 1;
    k->nfiles = bad ? -1 : n;
}

static void package(rd_t *r, mwpm_pkg_t *k) {
    for (u32 i = 0; i < sizeof *k; i++) ((u8 *)k)[i] = 0;
    if (!eat(r, '{')) { r->bad = 1; return; }
    if (eat(r, '}')) return;
    do {
        char key[16];
        if (!str(r, key, sizeof key, 0) || !eat(r, ':')) { r->bad = 1; return; }
#define FIELD(f) else if (same(key, #f)) str(r, k->f, sizeof k->f, 0)
        if (same(key, "size")) k->size = number(r);
        FIELD(name); FIELD(version); FIELD(title); FIELD(description); FIELD(author); FIELD(license); FIELD(path); FIELD(sha256); FIELD(file);
        else if (same(key, "keywords") && eat(r, '[')) names(r, k->keywords, sizeof k->keywords);
        else if (same(key, "dependencies") && eat(r, '[')) names(r, k->deps, sizeof k->deps);
        else if (same(key, "files") && eat(r, '[')) files(r, k);
#undef FIELD
        else skip(r, 3);
    } while (!r->bad && eat(r, ','));
    if (!eat(r, '}')) r->bad = 1;
}

int mwpm_index_each(const char *json, u32 len, void (*cb)(const mwpm_pkg_t *p, void *ctx), void *ctx) {
    rd_t r = { json, json + len, 0 };
    int count = 0, schema = 0, listed = 0;
    mwpm_pkg_t k;
    if (len > MWPM_INDEX_MAX || !eat(&r, '{')) return -1;
    if (!eat(&r, '}')) {
        do {
            char key[16];
            if (!str(&r, key, sizeof key, 0) || !eat(&r, ':')) return -1;
            if (same(key, "schema")) schema = (int)number(&r);
            else if (same(key, "packages")) {
                listed = 1;
                if (!eat(&r, '[')) return -1;
                if (eat(&r, ']')) continue;
                do {
                    package(&r, &k);
                    if (!r.bad && mwpm_name_ok(k.name) && k.version[0] && path_ok(k.path)) { count++; if (cb) cb(&k, ctx); }
                } while (!r.bad && eat(&r, ','));
                if (!eat(&r, ']')) return -1;
            } else skip(&r, 1);
        } while (!r.bad && eat(&r, ','));
        if (!eat(&r, '}')) return -1;
    }
    ws(&r);
    return (!r.bad && r.p == r.end && schema == 1 && listed) ? count : -1;
}

int mwpm_newer(const char *a, const char *b) {
    for (int part = 0; part < 3; part++) {
        u32 x = 0, y = 0;
        while (*a >= '0' && *a <= '9') { if (x < 1000000u) x = x * 10 + (u32)(*a - '0'); a++; }
        while (*b >= '0' && *b <= '9') { if (y < 1000000u) y = y * 10 + (u32)(*b - '0'); b++; }
        if (x != y) return x > y;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
    return 0;
}

static char low(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
static int has(const char *text, const char *word) {
    for (u32 i = 0; text[i]; i++) {
        u32 k = 0;
        while (word[k] && text[i + k] && low(text[i + k]) == low(word[k])) k++;
        if (!word[k]) return 1;
    }
    return 0;
}

int mwpm_match(const mwpm_pkg_t *p, const char *word) {
    return !word[0] || has(p->name, word) || has(p->title, word) || has(p->description, word) || has(p->keywords, word);
}
