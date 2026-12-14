/* SPDX-License-Identifier: GPL-3.0-only */
/* src/apps/shell_prompt.c (1.1-alpha-15-r): the prompt text user@pc:directory$ and where its coloured pieces are, run on the real kernel code.
 * The edges: an empty buffer, a buffer too small for everything, a directory that is too long (its END is kept, never cutting a Hangul syllable in half),
 * root and user, and the PC-name rules. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int32_t i32;
#include "../../src/apps/shell_prompt.c"

static int fails, checks;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void one(const char *user, const char *host, const char *dir, int root, const char *want, int w1, int w2) {
    char b[PROMPT_MAX]; int n1 = -1, n2 = -1;
    u32 l = prompt_compose(b, sizeof b, user, host, dir, root, &n1, &n2);
    CHECK(strcmp(b, want) == 0, "text: got \"%s\" want \"%s\"", b, want);
    CHECK(l == strlen(b), "length %u vs %zu for \"%s\"", l, strlen(b), want);
    CHECK(n1 == w1, "n1 %d want %d for \"%s\"", n1, w1, want);
    CHECK(n2 == w2, "n2 %d want %d for \"%s\"", n2, w2, want);
    /* the pieces must really be where they say */
    if (strlen(b) >= (size_t)(n1 + 1 + n2 + 2) && n1 >= 0 && n2 >= 0) {
        CHECK(b[n1] == ':', "colon is at n1 (%d) in \"%s\"", n1, b);
        CHECK(b[n1 + 1 + n2] == (root ? '#' : '$') && b[n1 + 2 + n2] == ' ' && b[n1 + 3 + n2] == 0, "tail after the directory in \"%s\"", b);
    }
}

int main(void) {
    one("guest", "Home-PC", "/mnt", 0, "guest@Home-PC:/mnt$ ", 13, 4);
    one("root", "Home-PC", "/home/docs", 1, "root@Home-PC:/home/docs# ", 12, 10);
    one("User", "MiniWin-PC", "/", 0, "User@MiniWin-PC:/$ ", 15, 1);
    /* exactly PROMPT_DIR_MAX bytes: not cut; one more: cut with "..." and the END kept */
    char d24[40], d25[40];
    memset(d24, 'a', 24); d24[24] = 0; memset(d25, 'b', 25); d25[25] = 0; d25[24] = 'Z';
    char want[PROMPT_MAX];
    snprintf(want, sizeof want, "u@h:%s$ ", d24);
    one("u", "h", d24, 0, want, 3, 24);
    snprintf(want, sizeof want, "u@h:...%s$ ", d25 + (25 - 21));
    one("u", "h", d25, 0, want, 3, 24);
    /* a Hangul directory: the cut moves forward to a syllable start, so the result is still valid UTF-8 */
    {
        /* 6 + 8 syllables (24 bytes) + 'x' = 31 bytes; the cut is 21 bytes from the end, which is the middle of a syllable (the 'x' shifts the tail by one) */
        const char *han = "/home/\xED\x95\x9C\xEA\xB8\x80\xED\x95\x9C\xEA\xB8\x80\xED\x95\x9C\xEA\xB8\x80\xED\x95\x9C\xEA\xB8\x80x";
        CHECK(strlen(han) == 31 && ((unsigned char)han[31 - 21] & 0xC0) == 0x80, "Hangul fixture: the raw cut lands inside a syllable");
        char b[PROMPT_MAX]; int n1, n2;
        prompt_compose(b, sizeof b, "a", "b", han, 0, &n1, &n2);
        const unsigned char *p = (const unsigned char *)b + n1 + 1;
        CHECK(p[0] == '.' && p[1] == '.' && p[2] == '.', "Hangul: starts with ...");
        CHECK((p[3] & 0xC0) != 0x80, "Hangul: the cut is not inside a syllable (byte %02X)", p[3]);
        CHECK(n2 <= PROMPT_DIR_MAX, "Hangul: directory part is %d bytes (max %d)", n2, PROMPT_DIR_MAX);
        int ok = 1; for (const unsigned char *q = (const unsigned char *)b; *q; q++) { if (*q >= 0xE0) { if ((q[1] & 0xC0) != 0x80 || (q[2] & 0xC0) != 0x80) ok = 0; q += 2; } else if (*q >= 0x80) ok = 0; }
        CHECK(ok, "Hangul: the whole prompt is valid UTF-8");
    }
    /* the longest possible prompt fits PROMPT_MAX */
    {
        char b[PROMPT_MAX]; int n1, n2;
        char dir[100]; memset(dir, 'd', 99); dir[99] = 0;
        u32 l = prompt_compose(b, sizeof b, "01234567890123456789", "0123456789abcdef", dir, 1, &n1, &n2);
        CHECK(l < PROMPT_MAX && l == strlen(b), "longest prompt is %u of %d", l, PROMPT_MAX);
        CHECK(strcmp(b + l - 2, "# ") == 0, "longest prompt still ends with the sign");
    }
    /* a buffer too small: always NUL-terminated, never writes past cap */
    for (u32 cap = 0; cap < 30; cap++) {
        char guard[64]; memset(guard, 0x5A, sizeof guard);
        int n1 = -1, n2 = -1;
        u32 l = prompt_compose(guard, cap, "guest", "Home-PC", "/mnt", 0, &n1, &n2);
        if (cap == 0) { CHECK(l == 0 && n1 == 0 && n2 == 0, "cap 0 gives nothing"); CHECK((u8)guard[0] == 0x5A, "cap 0 writes nothing"); continue; }
        CHECK(l < cap, "cap %u: length %u fits", cap, l);
        CHECK(guard[l] == 0, "cap %u: NUL after the text", cap);
        CHECK((u8)guard[cap] == 0x5A, "cap %u: nothing written past the buffer", cap);
        CHECK(n1 >= 0 && n2 >= 0 && (u32)n1 <= l && (u32)(n1 + n2) <= l + 1, "cap %u: pieces inside the text (n1 %d n2 %d len %u)", cap, n1, n2, l);
    }
    /* PC names */
    CHECK(prompt_host_ok("Home-PC", 16), "Home-PC ok");
    CHECK(prompt_host_ok("a", 16) && prompt_host_ok("_x", 16) && prompt_host_ok("A1-b_2", 16), "short and mixed names ok");
    CHECK(!prompt_host_ok("", 16), "empty is not ok");
    CHECK(!prompt_host_ok("-lead", 16), "a leading '-' is not ok");
    CHECK(prompt_host_ok("a-", 16), "a trailing '-' is ok");
    CHECK(prompt_host_ok("0123456789abcdef", 16), "exactly 16 is ok");
    CHECK(!prompt_host_ok("0123456789abcdefg", 16), "17 is not ok");
    CHECK(!prompt_host_ok("a b", 16) && !prompt_host_ok("a:b", 16) && !prompt_host_ok("a@b", 16) && !prompt_host_ok("a/b", 16) && !prompt_host_ok("a.b", 16), "space : @ / . are not ok");
    CHECK(!prompt_host_ok("\xED\x95\x9C", 16) && !prompt_host_ok("caf\xC3\xA9", 16), "non-ASCII is not ok");
    CHECK(prompt_host_ok("abc", 3) && !prompt_host_ok("abcd", 3), "max is respected");

    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
