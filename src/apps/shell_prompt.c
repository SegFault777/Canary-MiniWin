/* SPDX-License-Identifier: GPL-3.0-only */
/* shell_prompt.c -- the definitions of apps/shell_prompt.h. */
#include "apps/shell_prompt.h"

static u32 pp_put(char *out, u32 cap, u32 l, const char *s) {
    while (*s && l + 1 < cap) out[l++] = *s++;
    return l;
}

u32 prompt_compose(char *out, u32 cap, const char *user, const char *host, const char *dir, int root, int *n1, int *n2) {
    u32 l = 0, a;
    if (cap == 0) { *n1 = *n2 = 0; return 0; }
    l = pp_put(out, cap, l, user); l = pp_put(out, cap, l, "@"); l = pp_put(out, cap, l, host);
    *n1 = (int)l;
    l = pp_put(out, cap, l, ":");
    a = l;
    u32 n = 0; while (dir[n]) n++;
    const char *p = dir;
    if (n > PROMPT_DIR_MAX) {
        l = pp_put(out, cap, l, "...");
        p += n - (PROMPT_DIR_MAX - 3);
        while (((unsigned char)*p & 0xC0) == 0x80) p++;                  /* never start inside a Hangul syllable */
    }
    l = pp_put(out, cap, l, p);
    *n2 = (int)(l - a);
    l = pp_put(out, cap, l, root ? "# " : "$ ");
    out[l] = 0;
    return l;
}

int prompt_host_ok(const char *s, u32 max) {
    u32 n = 0;
    for (; s[n]; n++) {
        char c = s[n];
        int ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || (c == '-' && n > 0);
        if (!ok || n >= max) return 0;
    }
    return n > 0;
}
