/* SPDX-License-Identifier: GPL-3.0-only */
/* host_mwpkg_test.c -- sdk/include/mw_pkg.h on a package made by tools/mwsetup.py: what is in it, and that damaged or hostile ones are refused. */
#include <stdio.h>
#include <string.h>
#include "mw_pkg.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

int main(int argc, char **argv) {
    static unsigned char p[1 << 20], b[1 << 20];
    FILE *fp = fopen(argc > 1 ? argv[1] : "", "rb");
    if (!fp) { puts("no package"); return 2; }
    unsigned len = (unsigned)fread(p, 1, sizeof p, fp);
    fclose(fp);
    CHECK(mw_pkg_check(p, len));
    CHECK(!strcmp(mw_pkg_name(p), "hosttest") && !strcmp(mw_pkg_title(p), "Host Test") && !strcmp(mw_pkg_main(p), "APP.mwp"));
    CHECK(mw_pkg_count(p) == 2);
    mw_pkg_file_t f;
    mw_pkg_file(p, 1, &f);
    CHECK(!strcmp(f.path, "lib/data.txt") && f.size == 6 && !memcmp(f.data, "hello\n", 6));
    for (unsigned cut = 0; cut < len; cut++) CHECK(!mw_pkg_check(p, cut));
    for (unsigned i = 0; i < len; i += 1) {                               /* a changed byte of the header or of a file is noticed */
        if (i >= 16 && i < MW_PKG_HEADER) continue;                       /* (flags and texts may say something else) */
        if (i >= MW_PKG_HEADER && i < MW_PKG_HEADER + 2 * MW_PKG_ENTRY) continue;
        memcpy(b, p, len); b[i] ^= 0x01; CHECK(!mw_pkg_check(b, len));
    }
    static const char *const bad[] = { "../x", "/etc/x", "a//b", ".x", "a/.b", "", "a b" };
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) {
        memcpy(b, p, len); strcpy((char *)b + MW_PKG_HEADER, bad[i]); CHECK(!mw_pkg_check(b, len));
        CHECK(!mw_pkg_path_ok(bad[i], 48));
    }
    memcpy(b, p, len); strcpy((char *)b + 24, "a/b"); CHECK(!mw_pkg_check(b, len));          /* the folder is one name */
    printf("host_mwpkg: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
