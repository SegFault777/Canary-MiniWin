/* SPDX-License-Identifier: GPL-3.0-only */
/* host_slb_test.c -- sdk/include/mw_slb.h on a real library made by tools/build_slb.sh, run as 32-bit code: load at two addresses, call it,
 * and refuse damaged files. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "mw_slb.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static unsigned char *place(mw_lib_t *l, const unsigned char *f, unsigned len) {
    unsigned need = mw_slb_need(f, len);
    if (!need) return 0;
    unsigned char *m = mmap(0, need, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (m == MAP_FAILED) return 0;
    mw_slb_place(l, f, m);
    return m;
}

int main(int argc, char **argv) {
    static unsigned char f[MW_SLB_MAX + 1], bad[MW_SLB_MAX + 1];
    FILE *fp = fopen(argc > 1 ? argv[1] : "", "rb");
    if (!fp) { puts("no library"); return 2; }
    unsigned len = (unsigned)fread(f, 1, sizeof f, fp);
    fclose(fp);
    mw_lib_t a, b;
    CHECK(place(&a, f, len) != 0); CHECK(place(&b, f, len) != 0);
    CHECK(a.mem != b.mem);
    int (*add)(int, int) = mw_lib_sym(&a, "add"), (*cube)(int) = mw_lib_sym(&b, "cube");
    const char *(*word)(int) = mw_lib_sym(&b, "word");
    int *ca = mw_lib_sym(&a, "calls"), *cb = mw_lib_sym(&b, "calls");
    CHECK(add && cube && word && ca && cb);
    if (!fails) {
        CHECK(*ca == 0); CHECK(add(2, 3) == 5); CHECK(cube(7) == 343); CHECK(!strcmp(word(2), "two")); CHECK(!strcmp(word(9), "many"));
        CHECK(*ca == 1 && *cb == 3);                            /* each load has its own globals */
    }
    CHECK(!mw_lib_sym(&a, "cube_of")); CHECK(!mw_lib_sym(&a, "ad")); CHECK(!mw_lib_sym(&a, "addx")); CHECK(!mw_lib_sym(&a, ""));
    for (unsigned cut = 0; cut < len; cut++) CHECK(mw_slb_need(f, cut) == 0);
    CHECK(mw_slb_need(f, len + 1) == 0);
    static const unsigned at[] = { 0, 4, 8, 12, 16, 20 };
    for (unsigned i = 0; i < 6; i++) { memcpy(bad, f, len); bad[at[i] + 3] ^= 0x80; CHECK(mw_slb_need(bad, len) == 0); }
    memcpy(bad, f, len); memset(bad + MW_SLB_HEADER + mw_slb_u32(f + 8), 0xFF, 4); CHECK(mw_slb_need(bad, len) == 0);   /* a relocation outside */
    printf("host_slb: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
