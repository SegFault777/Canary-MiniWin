/* SPDX-License-Identifier: GPL-3.0-only */
/* host_memfill_test.c -- mm_zero() and mm_copy() of src/mm/heap/mm.h, the target's `rep stosl` / `rep movsl` version (built here with gcc -m32, which
 * defines __i386__ just as the kernel build does): every length from 0 to 40 bytes at every alignment offset, with guard bytes on both sides, must
 * change exactly the bytes asked for -- in particular the 1 to 3 bytes behind the last whole word, and not one byte beyond them (ring3.c copies a
 * program file into its page: stale bytes of the previous program past the end of the file must not come along).
 *   tools/test/run_host_memfill.sh */
#include <stdio.h>
#include <string.h>
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
#define IO_H
#include "../../src/mm/heap/mm.h"

static int checks = 0, failed = 0;
#define CHECK(c) do { checks++; if (!(c)) { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(void) {
    static u8 buf[256], ref[256], src[256];
    for (int i = 0; i < 256; i++) src[i] = (u8)(i * 7 + 3);
    for (u32 off = 0; off < 8; off++)
        for (u32 len = 0; len <= 40; len++) {
            memset(buf, 0xA5, sizeof buf); memset(ref, 0xA5, sizeof ref);
            memset(ref + 64 + off, 0, len); mm_zero(buf + 64 + off, len);
            CHECK(memcmp(buf, ref, sizeof buf) == 0);                        /* zero: exactly [off, off+len) changed */
            memset(buf, 0xA5, sizeof buf); memset(ref, 0xA5, sizeof ref);
            memcpy(ref + 64 + off, src + off, len); mm_copy(buf + 64 + off, src + off, len);
            CHECK(memcmp(buf, ref, sizeof buf) == 0);                        /* copy: exactly those bytes, from the right place */
        }
    static u8 page[4096], big[4096];
    memset(page, 0xFF, sizeof page); mm_zero(page, sizeof page);
    memset(big, 0, sizeof big); CHECK(memcmp(page, big, sizeof page) == 0);
    for (int i = 0; i < 4096; i++) big[i] = (u8)(i ^ (i >> 8));
    mm_copy(page, big, sizeof page); CHECK(memcmp(page, big, sizeof page) == 0);
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
