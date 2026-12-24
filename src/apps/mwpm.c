/* SPDX-License-Identifier: GPL-3.0-only */
/* mwpm.c -- see mwpm.h. `update` downloads index.json over HTTPS (the certificate is checked like MiniWeb's) and keeps it in /var/lib/mwpm; the other
 * commands only read that file. The network stack carries one request at a time, so MiniWeb and mwpm take turns. */
#include "apps/mwpm.h"
#include "apps/mwpm_index.h"
#include "apps/terminal.h"
#include "apps/web/fetch.h"
#include "apps/web/state.h"
#include "ui/clock.h"                      /* append_str(), append_uint() */
#include "drivers/serial/serial.h"
#include "fs/vfs/vfs.h"
#include "lib/string/util.h"
#include "mm/heap/mm.h"
#include "net/core/net.h"
#include "net/http/httpresp.h"
#include "net/http/https.h"
#include "net/udp/dns.h"

#define MWPM_HOST  "raw.githubusercontent.com"
#define MWPM_PATH  "/SegFault777/MiniWin-Packages/main/index.json"
#define MWPM_DIR   "/var/lib/mwpm"
#define MWPM_INDEX MWPM_DIR "/index.json"
#define MWPM_WAIT_SECONDS 30u

static enum { MP_IDLE, MP_DNS, MP_GET } mp = MP_IDLE;
static int mp_owner = 0;
static u32 mp_start = 0;

static void say(const char *a, const char *b, const char *c) {
    char v[TERM_COLS + 1]; u32 l = 0; v[0] = 0;
    append_str(v, &l, sizeof v, a); append_str(v, &l, sizeof v, b); append_str(v, &l, sizeof v, c);
    term_print(v);
}
static void say_num(const char *a, u32 n, const char *c) {
    char v[TERM_COLS + 1]; u32 l = 0; v[0] = 0;
    append_str(v, &l, sizeof v, a); append_uint(v, &l, sizeof v, n); append_str(v, &l, sizeof v, c);
    term_print(v);
}

int mwpm_busy(void) { return mp != MP_IDLE; }

/* Ends the download with a line in the shell that asked for it (nothing if that shell has been closed). */
static void finish(const char *a, const char *b) {
    if (mp == MP_GET) https_client.state = HTTPS_IDLE;             /* MiniWeb must not take our answer for its page */
    mp = MP_IDLE;
    serial_puts("[MWPM] "); serial_puts(a); serial_puts(b); serial_puts("\n");
    int keep = term_sel; term_sel = mp_owner;
    if (term_session_on) say(a, b, "");
    term_sel = keep;
}

void mwpm_abort(void) { if (mp != MP_IDLE) finish("mwpm: update stopped, the network is needed elsewhere", ""); }

static void save(void) {
    if (hr.status != 200 || hr.encoded || hr.truncated) { finish("mwpm: the repository did not send the index", ""); return; }
    const u8 *body = HR_BUF + hr.body_start;
    int n = mwpm_index_each((const char *)body, hr.body_len, 0, 0);
    if (n < 0) { finish("mwpm: what came back is not a package index", ""); return; }
    int was = vfs_priv; vfs_priv = 1;                              /* /var is a system directory; `update` was allowed only to root */
    vfs_mkdir("/var/lib"); vfs_mkdir(MWPM_DIR);
    int e = vfs_write(MWPM_INDEX, body, hr.body_len, 0);
    vfs_priv = was;
    if (e) { finish("mwpm: the index could not be saved (disk full or read-only)", ""); return; }
    char v[64]; u32 l = 0; v[0] = 0;
    append_uint(v, &l, sizeof v, (u32)n); append_str(v, &l, sizeof v, n == 1 ? " package in the index" : " packages in the index");
    finish("mwpm: updated, ", v);
}

void mwpm_poll(void) {
    if (mp == MP_IDLE) return;
    if (net_wall_seconds() - mp_start > MWPM_WAIT_SECONDS && net_wall_seconds() >= mp_start) { finish("mwpm: no answer from ", MWPM_HOST); return; }
    if (mp == MP_DNS) {
        if (dns_client.state == DNS_FAILED) { finish("mwpm: cannot find ", MWPM_HOST); return; }
        if (dns_client.state != DNS_RESOLVED) return;
        u8 seed[16]; web_make_entropy_seed(seed);
        mp = MP_GET;
        https_get(dns_client.result_ip, 443, MWPM_HOST, MWPM_PATH, seed);
        return;
    }
    if (https_client.state != HTTPS_DONE && https_client.state != HTTPS_FAILED && https_client.state != HTTPS_IDLE) https_poll(web_now_packed());
    if (https_client.state == HTTPS_DONE) save();
    else if (https_client.state != HTTPS_CONNECTING && https_client.state != HTTPS_SENDING_REQUEST && https_client.state != HTTPS_AWAITING_RESPONSE)
        finish("mwpm: the secure connection to the repository failed", "");
}

static void update(void) {
    if (!term_is_root) { term_print("mwpm: update needs root (type root first)"); return; }
    if (mp != MP_IDLE || web_busy()) { term_print("mwpm: the network is busy, try again in a moment"); return; }
    if (!net_cfg.ready) { term_print("mwpm: no network yet"); return; }
    mp = MP_DNS; mp_owner = term_sel; mp_start = net_wall_seconds();
    say("mwpm: fetching the index from ", MWPM_HOST, " ...");
    dns_resolve(MWPM_HOST);
}

typedef struct { const char *word; u32 found; int info; } ask_t;

static void show(const mwpm_pkg_t *p, void *ctx) {
    ask_t *a = ctx;
    if (a->info) {
        if (!term_streq(p->name, a->word)) return;
        a->found++;
        say("name        ", p->name, ""); say("version     ", p->version, ""); say("title       ", p->title, "");
        term_print_wrapped(p->description, 2);
        say("author      ", p->author, ""); say("license     ", p->license, "");
        say_num("size        ", p->size, " bytes");
    } else if (mwpm_match(p, a->word)) {
        a->found++;
        char v[TERM_COLS + 1]; u32 l = 0; v[0] = 0;
        append_str(v, &l, sizeof v, p->name); append_str(v, &l, sizeof v, " "); append_str(v, &l, sizeof v, p->version);
        append_str(v, &l, sizeof v, " - "); append_str(v, &l, sizeof v, p->title);
        term_print(v);
    }
}

static void query(const char *word, int info) {
    u8 *buf = kmalloc(MWPM_INDEX_MAX);
    if (!buf) { term_print("mwpm: not enough memory"); return; }
    u32 len = 0;
    if (vfs_read(MWPM_INDEX, buf, MWPM_INDEX_MAX, &len, 0) != 0) term_print("mwpm: no package list yet: run mwpm update (as root)");
    else {
        ask_t a = { word, 0, info };
        if (mwpm_index_each((const char *)buf, len, show, &a) < 0) term_print("mwpm: the saved list is damaged: run mwpm update");
        else if (!a.found) say("mwpm: ", info ? "no package called " : "nothing matches ", word);
    }
    kfree(buf);
}

void term_cmd_mwpm(const char *op, const char *arg) {
    if (term_streq(op, "update")) update();
    else if (term_streq(op, "search")) query(arg, 0);
    else if (term_streq(op, "info") && arg[0]) query(arg, 1);
    else if (term_streq(op, "install") || term_streq(op, "remove") || term_streq(op, "upgrade")) say("mwpm: ", op, " is not in this version yet");
    else {
        term_print("usage: mwpm update          fetch the package list (root)");
        term_print("       mwpm search [word]   look for packages");
        term_print("       mwpm info <name>     about one package");
    }
}
