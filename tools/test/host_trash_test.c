/* SPDX-License-Identifier: GPL-3.0-only */
/* host_trash_test.c -- src/fs/vfs/trash.c on a RAM disk: put, restore, name clashes, purge of a tree, empty, and what is refused. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IO_H
typedef unsigned char  u8;
typedef unsigned short u16;
typedef unsigned int   u32;
typedef int            i32;

#define DISK_SECTORS 4000u
static u8 disk[DISK_SECTORS * 512];
static int blk_read(int d, u32 lba, void *buf) { (void)d; if (lba >= DISK_SECTORS) return 0; memcpy(buf, disk + (size_t)lba * 512, 512); return 1; }
static int blk_write(int d, u32 lba, const void *buf) { (void)d; if (lba >= DISK_SECTORS) return 0; memcpy(disk + (size_t)lba * 512, buf, 512); return 1; }
#include "../../src/fs/mwfs/mwfs.c"
#include "../../src/fs/vfs/vfs.c"
#include "../../src/fs/vfs/trash.c"

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static int has(const char *p) { vfs_node_t n; return vfs_stat(p, &n) == MWFS_OK; }
static void put(const char *p, const char *text) { CHECK(vfs_write(p, (const u8 *)text, (u32)strlen(text), 0) == MWFS_OK); }
static int reads(const char *p, const char *text) {
    char b[64]; u32 len = 0;
    return vfs_read(p, (u8 *)b, sizeof b, &len, 0) == MWFS_OK && len == strlen(text) && !memcmp(b, text, len);
}

int main(void) {
    mwfs_vol_t *v = &vfs_vols[0];
    v->used = 1; v->base = 0; v->sectors = DISK_SECTORS;
    CHECK(mwfs_mkfs(v, "TEST") == MWFS_OK);
    CHECK(vfs_mount_root(0, 0, DISK_SECTORS) == MWFS_OK);
    vfs_priv = 1;
    CHECK(vfs_mkdir("/usr") == MWFS_OK); CHECK(vfs_mkdir("/usr/desk") == MWFS_OK);
    vfs_priv = 0;

    CHECK(trash_is_empty());
    put("/usr/desk/a.txt", "first");
    CHECK(trash_put("/usr/desk/a.txt") == MWFS_OK);
    CHECK(!has("/usr/desk/a.txt")); CHECK(reads("/trash/a.txt", "first")); CHECK(!trash_is_empty());
    put("/usr/desk/a.txt", "second");
    CHECK(trash_put("/usr/desk/a.txt") == MWFS_OK);
    CHECK(reads("/trash/a (2).txt", "second"));
    CHECK(trash_restore("a.txt") == MWFS_OK);
    CHECK(reads("/usr/desk/a.txt", "first")); CHECK(!has("/trash/a.txt"));
    CHECK(trash_restore("a (2).txt") == MWFS_OK);                /* the name is taken: it comes back with a number */
    CHECK(reads("/usr/desk/a (2).txt", "second"));               /* (the original name was a.txt) */
    CHECK(reads("/usr/desk/a.txt", "first"));
    CHECK(trash_restore("a.txt") == MWFS_E_NOENT);

    /* a folder with things in it, restored after its parent is gone; then one purged */
    CHECK(vfs_mkdir("/tmp/p") == MWFS_OK); CHECK(vfs_mkdir("/tmp/p/d") == MWFS_OK); CHECK(vfs_mkdir("/tmp/p/d/e") == MWFS_OK);
    put("/tmp/p/d/e/f", "deep");
    CHECK(trash_put("/tmp/p/d") == MWFS_OK);
    CHECK(reads("/trash/d/e/f", "deep"));
    CHECK(vfs_rm("/tmp/p") == MWFS_OK);
    CHECK(trash_restore("d") == MWFS_OK);
    CHECK(reads("/tmp/p/d/e/f", "deep"));
    CHECK(trash_put("/tmp/p") == MWFS_OK);
    CHECK(trash_purge("p") == MWFS_OK);
    CHECK(!has("/trash/p")); CHECK(trash_restore("p") == MWFS_E_NOENT);

    /* refused */
    CHECK(trash_put("/trash") == MWFS_E_RO);                     /* a user may not move a top-level folder at all */
    vfs_priv = 1; CHECK(trash_put("/trash") == MWFS_E_PERM); vfs_priv = 0;   /* and root cannot put the can into itself */
    CHECK(trash_put("/") == MWFS_E_PERM);
    CHECK(trash_put("/etc") == MWFS_E_RO);                       /* the system's folders, as a user */
    CHECK(trash_put("/tmp/nothing") == MWFS_E_NOENT);
    put("/tmp/x", "x"); CHECK(trash_put("/tmp/x") == MWFS_OK); CHECK(trash_put("/trash/x") == MWFS_E_PERM);
    CHECK(trash_under("/trash/x")); CHECK(trash_under("/TRASH/x/y")); CHECK(!trash_under("/trash")); CHECK(!trash_under("/trashy/x"));
    CHECK(vfs_priv == 0);

    /* a name as long as names get still gets a number, and no Hangul syllable is cut */
    char longp[96] = "/tmp/", want[64];
    for (int i = 0; i < 10; i++) strcat(longp, "\xEA\xB0\x80");           /* 30 bytes */
    if (mwfs_name_ok(longp + 5)) {
        put(longp, "1"); CHECK(trash_put(longp) == MWFS_OK);
        put(longp, "2"); CHECK(trash_put(longp) == MWFS_OK);
        mwfs_dirent_t e; vfs_node_t d; CHECK(vfs_stat("/trash", &d) == MWFS_OK);
        for (u32 i = 0; mwfs_dir_nth(v, d.ino, i, &e) == 1; i++) { snprintf(want, sizeof want, "%s", e.name); size_t l = strlen(want); if (l > 4 && !strcmp(want + l - 4, " (2)")) CHECK((l - 4) % 3 == 0); }
    }

    CHECK(vfs_mkdir("/trash/more") == MWFS_OK); put("/trash/more/z", "z");
    CHECK(trash_empty() == MWFS_OK);
    CHECK(trash_is_empty()); CHECK(!has(TRASH_INDEX)); CHECK(has("/trash"));
    { mwfs_report_t r; CHECK(mwfs_check(v, 0, &r) == MWFS_OK); }
    printf("host_trash: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
