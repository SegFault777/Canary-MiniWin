/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of src/apps/mwpm_index.c: the real index of the package repository's shape, broken inputs, and a fuzz run (ASan + UBSan). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "apps/mwpm_index.h"

static int checks, fails;
#define CHECK(x) do { checks++; if (!(x)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static mwpm_pkg_t got[8]; static int ngot;
static void keep(const mwpm_pkg_t *p, void *ctx) { (void)ctx; if (ngot < 8) got[ngot++] = *p; }

/* the text goes into an exactly sized heap block, so that reading past the end is seen */
static int run(const char *s, size_t n) {
    char *h = malloc(n ? n : 1); memcpy(h, s, n); ngot = 0;
    int r = mwpm_index_each(h, (u32)n, keep, 0); free(h); return r;
}
#define RUN(s) run(s, strlen(s))

static const char *GOOD =
    "{\n \"schema\": 1,\n \"packages\": [\n  {\"name\": \"hello\", \"version\": \"1.0.0\", \"title\": \"Hello\", \"description\": \"Greets you.\", \"author\": \"A\", \"license\": \"GPL-3.0-only\",\n"
    "   \"file\": \"HELLO.MWP\", \"abi\": 4, \"min_miniwin\": \"1.1-alpha-15\", \"keywords\": [\"example\", \"greet\"], \"dependencies\": [], \"size\": 2806, \"sha256\": \"ab\", \"path\": \"dist/hello/1.0.0/HELLO.MWP\"},\n"
    "  {\"name\": \"text-editor-plus\", \"version\": \"0.2.0\", \"title\": \"Editor\", \"keywords\": [], \"size\": 9, \"path\": \"dist/x/y.MWP\", \"extra\": {\"a\": [1, -2.5e3, true, null, \"s\"]}}\n ]\n}\n";

int main(void) {
    CHECK(RUN(GOOD) == 2 && ngot == 2);
    CHECK(!strcmp(got[0].name, "hello") && !strcmp(got[0].version, "1.0.0") && got[0].size == 2806);
    CHECK(!strcmp(got[0].keywords, "example greet") && !strcmp(got[0].path, "dist/hello/1.0.0/HELLO.MWP"));
    CHECK(mwpm_match(&got[0], "GREET") && mwpm_match(&got[0], "") && !mwpm_match(&got[0], "editor") && mwpm_match(&got[1], "editor"));
    CHECK(RUN("{\"schema\":1,\"packages\":[]}") == 0);
    CHECK(RUN("{\"schema\":2,\"packages\":[]}") == -1);
    CHECK(RUN("{\"schema\":1}") == -1);
    CHECK(RUN("") == -1 && RUN("<html>404</html>") == -1 && RUN("{\"schema\":1,\"packages\":[]} x") == -1);
    CHECK(RUN("{\"schema\":1,\"packages\":[{\"name\":\"../x\",\"version\":\"1\",\"path\":\"dist/a\"}]}") == 0);       /* bad name */
    CHECK(RUN("{\"schema\":1,\"packages\":[{\"name\":\"a\",\"version\":\"1\",\"path\":\"dist/../etc\"}]}") == 0);    /* bad path */
    CHECK(RUN("{\"schema\":1,\"packages\":[{\"name\":\"a\",\"version\":\"1\",\"path\":\"/etc/passwd\"}]}") == 0);
    CHECK(RUN("{\"schema\":1,\"packages\":[{\"name\":\"a\",\"version\":\"1\",\"path\":\"dist/a\",\"size\":99999999999}]}") == -1);
    CHECK(RUN("{\"schema\":1,\"packages\":[{\"name\":\"a\",\"version\":\"1\",\"path\":\"dist/a\",\"title\":\"a\\u001bb\"}]}") == 1 && !strcmp(got[0].title, "a?b"));
    char deep[4096]; int n = sprintf(deep, "{\"x\":"); for (int i = 0; i < 2000; i++) deep[n++] = '['; CHECK(run(deep, (size_t)n) == -1);
    for (size_t cut = 0; cut + 3 < strlen(GOOD); cut++) CHECK(run(GOOD, cut) == -1);               /* every truncation */
    srand(1);
    size_t len = strlen(GOOD);
    for (int i = 0; i < 100000; i++) {
        char m[1024]; memcpy(m, GOOD, len);
        for (int k = rand() % 6; k >= 0; k--) m[rand() % (int)len] = (char)(rand() % 4 ? "{}[]\",:\\ 0a"[rand() % 11] : rand() % 256);
        int r = run(m, len - (size_t)(rand() % 5));
        if (r > 2 + 1) { CHECK(0); break; }
    }
    CHECK(mwpm_name_ok("a-1") && !mwpm_name_ok("") && !mwpm_name_ok("-a") && !mwpm_name_ok("A") && !mwpm_name_ok("abcdefghijklmnopqrstuvwxyzabcdef"));
    CHECK(mwpm_file_ok("HELLO.MWP") && mwpm_file_ok("A_1-B.MWP") && !mwpm_file_ok(".MWP") && !mwpm_file_ok("a.MWP") && !mwpm_file_ok("../X.MWP") && !mwpm_file_ok("X.MWPx") && !mwpm_file_ok("X/Y.MWP"));
    ngot = 0; CHECK(RUN(GOOD) == 2 && !strcmp(got[0].file, "HELLO.MWP"));
    CHECK(mwpm_newer("1.0.1", "1.0.0") && mwpm_newer("1.10.0", "1.9.9") && mwpm_newer("2.0.0", "1.99.99"));
    CHECK(!mwpm_newer("1.0.0", "1.0.0") && !mwpm_newer("1.0.0", "1.0.1") && !mwpm_newer("", "") && !mwpm_newer("x", "1.0.0"));
    ngot = 0; CHECK(RUN("{\"schema\":1,\"packages\":[{\"name\":\"a\",\"version\":\"1\",\"path\":\"dist/a\",\"dependencies\":[\"b\",\"c\"]}]}") == 1 && !strcmp(got[0].deps, "b c"));
    /* extra files (1.1-alpha-15-ap) */
    CHECK(mwpm_extra_ok("lib/mathlib.slb") && mwpm_extra_ok("words.txt") && mwpm_extra_ok("data/a_b-1.bin"));
    CHECK(!mwpm_extra_ok("") && !mwpm_extra_ok("/etc/x") && !mwpm_extra_ok("../x") && !mwpm_extra_ok("lib/../x") && !mwpm_extra_ok(".hidden"));
    CHECK(!mwpm_extra_ok("a/b/c") && !mwpm_extra_ok("lib/") && !mwpm_extra_ok("OTHER.mwp") && !mwpm_extra_ok("x.MWP") && !mwpm_extra_ok("a b") && !mwpm_extra_ok("a\\b"));
    CHECK(!mwpm_extra_ok("abcdefghijklmnopqrstuvwxyz01"));
#define ONE(files) "{\"schema\":1,\"packages\":[{\"name\":\"p\",\"version\":\"1.0.0\",\"path\":\"dist/p/1.0.0/P.MWP\",\"files\":" files "}]}"
    ngot = 0; CHECK(RUN(ONE("[{\"name\":\"lib/m.slb\",\"size\":300,\"sha256\":\"ab\",\"x\":[1]},{\"name\":\"d.txt\",\"size\":5}]")) == 1);
    CHECK(got[0].nfiles == 2 && !strcmp(got[0].files[0].name, "lib/m.slb") && got[0].files[0].size == 300 && !strcmp(got[0].files[0].sha256, "ab") && !strcmp(got[0].files[1].name, "d.txt"));
    ngot = 0; CHECK(RUN(ONE("[]")) == 1 && got[0].nfiles == 0);
    ngot = 0; CHECK(RUN(ONE("[{\"name\":\"../x\",\"size\":1}]")) == 1 && got[0].nfiles == -1);
    ngot = 0; CHECK(RUN(ONE("[{\"name\":\"x\"}]")) == 1 && got[0].nfiles == -1);
    ngot = 0; CHECK(RUN(ONE("[{\"name\":\"1\",\"size\":1},{\"name\":\"2\",\"size\":1},{\"name\":\"3\",\"size\":1},{\"name\":\"4\",\"size\":1},{\"name\":\"5\",\"size\":1},{\"name\":\"6\",\"size\":1},{\"name\":\"7\",\"size\":1},{\"name\":\"8\",\"size\":1},{\"name\":\"9\",\"size\":1}]")) == 1 && got[0].nfiles == -1);
    CHECK(RUN(ONE("[{\"name\":")) == -1); CHECK(RUN(ONE("[5]")) == -1);
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
