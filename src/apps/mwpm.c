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
#include "apps/minifiles.h"                  /* fx_resync_desktop() */
#include "fs/mwfs/fs.h"                     /* fs_rescan_progs() */
#include "fs/vfs/vfs.h"
#include "lib/string/util.h"
#include "mm/heap/mm.h"
#include "net/core/net.h"
#include "net/http/http.h"
#include "net/http/httpresp.h"
#include "net/http/https.h"
#include "net/udp/dns.h"
#include "security/crypto/sha256.h"

#define MWPM_HOST  "raw.githubusercontent.com"
#define MWPM_BASE  "/SegFault777/MiniWin-Packages/main/"
#define MWPM_DIR   "/var/lib/mwpm"
#define MWPM_INDEX MWPM_DIR "/index.json"
#define MWPM_DB    MWPM_DIR "/db"                  /* one file per installed package: "version\nfile\n", then one line per extra file */
#define MWPM_REC_MAX 512u
#define MWPM_NAME_MAX 24u                          /* a package is listed as a program under its name: PROG_NAME_MAXLEN */
#define MWPM_PKG_MAX  245760u                      /* one file: it must fit the 256 KB response buffer with its headers */
#define MWPM_WAIT_SECONDS 30u

static enum { MP_IDLE, MP_DNS, MP_GET } mp = MP_IDLE;
static int mp_owner = 0;
static u32 mp_start = 0;
static int mp_installing = 0;                      /* 0: the request is for the index, 1: for `want`'s program */
static mwpm_pkg_t want;
static int step = 0;                               /* the file being fetched: 0 .. want.nfiles-1 the extras, want.nfiles the program */
static int staging = 0;                            /* "<file>.new" files exist */
static void fetch(const char *rel);
#define MWPM_QUEUE 8
static char queue[MWPM_QUEUE][MWPM_NAME_MAX + 1];  /* what is still to be installed, dependencies first */
static int queued = 0, at = 0;
static void next(void);
#ifndef MWPM_TEST_PORT
static const char *mp_path = "";
#endif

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

/* "/progs/<name>/<file>" of the k-th file of `want` (k == nfiles: the program), with `tail` after it */
static void wanted_path(char *out, u32 cap, int k, const char *tail) {
    u32 l = 0; out[0] = 0;
    append_str(out, &l, cap, "/progs/"); append_str(out, &l, cap, want.name); append_str(out, &l, cap, "/");
    append_str(out, &l, cap, k < want.nfiles ? want.files[k].name : want.file); append_str(out, &l, cap, tail);
}
/* the folder an extra file is in, if it is in one */
static int wanted_dir(char *out, u32 cap, int k) {
    wanted_path(out, cap, k, "");
    int cut = 0, slashes = 0;
    for (int i = 0; out[i]; i++) if (out[i] == '/') { cut = i; slashes++; }
    out[cut] = 0;
    return slashes > 3;
}
/* A download that failed leaves what was installed as it was: only the staged files go (and the folders, when they are empty). */
static void discard(void) {
    char p[128];
    int was = vfs_priv; vfs_priv = 1;
    for (int k = 0; k <= want.nfiles; k++) { wanted_path(p, sizeof p, k, ".new"); vfs_rm(p); if (wanted_dir(p, sizeof p, k)) vfs_rm(p); }
    u32 l = 0; append_str(p, &l, sizeof p, "/progs/"); append_str(p, &l, sizeof p, want.name); vfs_rm(p);
    vfs_priv = was; staging = 0;
}

/* Ends the download with a line in the shell that asked for it (nothing if that shell has been closed). */
static void finish(const char *a, const char *b) {
    if (mp == MP_GET) { https_client.state = HTTPS_IDLE; http_client.state = HTTP_IDLE; }   /* MiniWeb must not take our answer for its page */
    mp = MP_IDLE;
    if (staging) discard();
    serial_puts("[MWPM] "); serial_puts(a); serial_puts(b); serial_puts("\n");
    int keep = term_sel; term_sel = mp_owner;
    if (term_session_on) say(a, b, "");
    term_sel = keep;
}

void mwpm_abort(void) { if (mp != MP_IDLE) finish("mwpm: stopped, MiniWeb needs the net", ""); }

/* "/var/lib/mwpm/db/<name>" or "/progs/<name>[/<file>]" */
static void path3(char *out, u32 cap, const char *a, const char *b, const char *c) {
    u32 l = 0; out[0] = 0;
    append_str(out, &l, cap, a); append_str(out, &l, cap, b); append_str(out, &l, cap, c);
}

/* The installed record of a package: its version and file name. 0 when it is not installed. */
static int installed(const char *name, char *version, char *file) {
    char path[64]; static char rec[MWPM_REC_MAX]; u32 len = 0, i = 0, n = 0;
    path3(path, sizeof path, MWPM_DB, "/", name);
    if (vfs_read(path, (u8 *)rec, sizeof rec, &len, 0) != 0) return 0;
    while (i < len && rec[i] != '\n' && n < 15) version[n++] = rec[i++];
    version[n] = 0; n = 0; i++;
    while (i < len && rec[i] != '\n' && n < 31) file[n++] = rec[i++];
    file[n] = 0;
    return mwpm_file_ok(file);
}

/* The desktop and `run` see what is in /progs now. */
static void refresh_programs(void) { fs_rescan_progs(); fx_resync_desktop(); }

static void save_index(const u8 *body, u32 len) {
    int n = mwpm_index_each((const char *)body, len, 0, 0);
    if (n < 0) { finish("mwpm: that is not a package list", ""); return; }
    int was = vfs_priv; vfs_priv = 1;                              /* /var is a system directory; `update` was allowed only to root */
    vfs_mkdir("/var/lib"); vfs_mkdir(MWPM_DIR);
    int e = vfs_write(MWPM_INDEX, body, len, 0);
    vfs_priv = was;
    if (e) { finish("mwpm: cannot save the list (disk full?)", ""); return; }
    char v[64]; u32 l = 0; v[0] = 0;
    append_uint(v, &l, sizeof v, (u32)n); append_str(v, &l, sizeof v, n == 1 ? " package in the index" : " packages in the index");
    finish("mwpm: updated, ", v);
}

/* Removes the extra files an installed package's record lists, except those `keep` still has; empty folders go too. */
static void remove_extras(const char *name, const mwpm_pkg_t *keep) {
    static char rec[MWPM_REC_MAX]; char path[64], p[128]; u32 len = 0, i = 0;
    path3(path, sizeof path, MWPM_DB, "/", name);
    if (vfs_read(path, (u8 *)rec, sizeof rec, &len, 0) != 0) return;
    for (int line = 0; i < len; line++) {
        char rel[48]; u32 n = 0;
        while (i < len && rec[i] != '\n') { if (n < sizeof rel - 1) rel[n++] = rec[i]; i++; }
        rel[n] = 0; i++;
        if (line < 2 || !mwpm_extra_ok(rel)) continue;
        int kept = 0;
        for (int k = 0; keep && k < keep->nfiles; k++) kept |= term_streq(keep->files[k].name, rel);
        if (kept) continue;
        u32 l = 0; p[0] = 0;
        append_str(p, &l, sizeof p, "/progs/"); append_str(p, &l, sizeof p, name); append_str(p, &l, sizeof p, "/"); append_str(p, &l, sizeof p, rel);
        vfs_rm(p);
        int cut = 0, slashes = 0;
        for (int k = 0; p[k]; k++) if (p[k] == '/') { cut = k; slashes++; }
        if (slashes > 3) { p[cut] = 0; vfs_rm(p); }
    }
}

/* Every file is downloaded and checked: put them in place, then the record. */
static int commit(void) {
    static char rec[MWPM_REC_MAX]; char from[128], to[128], recpath[64], oldv[16], oldf[32]; u32 l = 0;
    path3(recpath, sizeof recpath, MWPM_DB, "/", want.name);
    rec[0] = 0;
    append_str(rec, &l, sizeof rec, want.version); append_str(rec, &l, sizeof rec, "\n"); append_str(rec, &l, sizeof rec, want.file); append_str(rec, &l, sizeof rec, "\n");
    for (int k = 0; k < want.nfiles; k++) { append_str(rec, &l, sizeof rec, want.files[k].name); append_str(rec, &l, sizeof rec, "\n"); }
    int had = installed(want.name, oldv, oldf), e = 0;
    vfs_mkdir(MWPM_DB);
    if (had) remove_extras(want.name, &want);
    for (int k = 0; k <= want.nfiles && !e; k++) {
        wanted_path(from, sizeof from, k, ".new"); wanted_path(to, sizeof to, k, "");
        vfs_rm(to);
        e = vfs_mv(from, to);
    }
    if (!e && had && !term_streq(oldf, want.file)) { u32 n = 0; from[0] = 0; append_str(from, &n, sizeof from, "/progs/"); append_str(from, &n, sizeof from, want.name); append_str(from, &n, sizeof from, "/"); append_str(from, &n, sizeof from, oldf); vfs_rm(from); }
    if (!e) e = vfs_write(recpath, (const u8 *)rec, l, 0);
    return e;
}

static void fetch_step(void) {
    static char rel[160];
    if (step >= want.nfiles) { fetch(want.path); return; }
    u32 l = 0, cut = 0; rel[0] = 0;                                 /* the extra files lie beside the program: dist/<name>/<version>/ */
    append_str(rel, &l, sizeof rel, want.path);
    for (u32 i = 0; rel[i]; i++) if (rel[i] == '/') cut = i + 1;
    l = cut; rel[l] = 0;
    append_str(rel, &l, sizeof rel, want.files[step].name);
    fetch(rel);
}

/* A file that was downloaded: kept only if it is, byte for byte, the one the index describes. */
static void save_package(const u8 *body, u32 len) {
    static const char hex[] = "0123456789abcdef";
    u8 d[32]; char got[65], p[128];
    sha256(body, len, d);
    for (int i = 0; i < 32; i++) { got[2 * i] = hex[d[i] >> 4]; got[2 * i + 1] = hex[d[i] & 15]; }
    got[64] = 0;
    int extra = step < want.nfiles;
    if (len != (extra ? want.files[step].size : want.size) || !term_streq(got, extra ? want.files[step].sha256 : want.sha256)) { finish("mwpm: bad download, not installed", ""); return; }
    int was = vfs_priv; vfs_priv = 1;
    u32 l = 0; p[0] = 0; append_str(p, &l, sizeof p, "/progs/"); append_str(p, &l, sizeof p, want.name);
    vfs_mkdir(p);
    if (wanted_dir(p, sizeof p, step)) vfs_mkdir(p);
    wanted_path(p, sizeof p, step, ".new");
    staging = 1;
    int e = vfs_write(p, body, len, 0);
    if (!e && !extra) { e = commit(); if (!e) staging = 0; }
    vfs_priv = was;
    if (e) { finish("mwpm: cannot write it (disk full?)", ""); return; }
    if (extra) {                                                    /* the next file, on the same connection slot */
        if (mp == MP_GET) { https_client.state = HTTPS_IDLE; http_client.state = HTTP_IDLE; }
        step++;
        int keep = term_sel; term_sel = mp_owner; fetch_step(); term_sel = keep;
        return;
    }
    refresh_programs();
    finish("mwpm: installed. run ", want.name);
    at++;
    next();
}

static void received(void) {
    if (hr.status != 200 || hr.encoded || hr.truncated) { finish("mwpm: the server did not send it", ""); return; }
    if (mp_installing) save_package(HR_BUF + hr.body_start, hr.body_len);
    else save_index(HR_BUF + hr.body_start, hr.body_len);
}

/* Starts the download of MWPM_BASE + rel. A test build (-DMWPM_TEST_PORT=n, never a release) takes it from plain HTTP on the gateway, i.e. the machine
 * that runs QEMU: tools/test/qemu_mwpm_install.sh. */
static void fetch(const char *rel) {
    static char url[160];
    mp_owner = term_sel; mp_start = net_wall_seconds();
#ifdef MWPM_TEST_PORT
    path3(url, sizeof url, "/", rel, "");
    mp = MP_GET;
    http_get(net_cfg.gateway_ip, MWPM_TEST_PORT, "10.0.2.2", url);
#else
    path3(url, sizeof url, MWPM_BASE, rel, "");
    mp_path = url; mp = MP_DNS;
    dns_resolve(MWPM_HOST);
#endif
}

void mwpm_poll(void) {
    if (mp == MP_IDLE) return;
    if (net_wall_seconds() >= mp_start && net_wall_seconds() - mp_start > MWPM_WAIT_SECONDS) { finish("mwpm: no answer from ", MWPM_HOST); return; }
#ifdef MWPM_TEST_PORT
    http_state_t h = http_poll();
    if (h == HTTP_DONE) received();
    else if (h == HTTP_FAILED) finish("mwpm: the test server did not answer", "");
#else
    if (mp == MP_DNS) {
        if (dns_client.state == DNS_FAILED) { finish("mwpm: cannot find ", MWPM_HOST); return; }
        if (dns_client.state != DNS_RESOLVED) return;
        u8 seed[16]; web_make_entropy_seed(seed);
        mp = MP_GET;
        https_get(dns_client.result_ip, 443, MWPM_HOST, mp_path, seed);
        return;
    }
    if (https_client.state != HTTPS_DONE && https_client.state != HTTPS_FAILED && https_client.state != HTTPS_IDLE) https_poll(web_now_packed());
    if (https_client.state == HTTPS_DONE) received();
    else if (https_client.state != HTTPS_CONNECTING && https_client.state != HTTPS_SENDING_REQUEST && https_client.state != HTTPS_AWAITING_RESPONSE)
        finish("mwpm: secure connection failed", "");
#endif
}

/* May a command that changes the system and downloads start now? Says why not. */
static int ready(const char *op) {
    if (!term_is_root) { say("mwpm: ", op, " needs root (type root first)"); return 0; }
    if (mp != MP_IDLE || web_busy()) { term_print("mwpm: network busy, try again"); return 0; }
    if (!net_cfg.ready) { term_print("mwpm: no network yet"); return 0; }
    return 1;
}

static void update(void) {
    if (!ready("update")) return;
    mp_installing = 0;
    term_print("mwpm: fetching the list ...");
    fetch("index.json");
}

static void pick(const mwpm_pkg_t *p, void *ctx) { if (term_streq(p->name, want.name)) { want = *p; *(int *)ctx = 1; } }

/* The saved index, in a kmalloc block the caller frees; 0 (and a line why) when there is none. */
static u8 *load_index(u32 *len) {
    u8 *buf = kmalloc(MWPM_INDEX_MAX);
    if (!buf) { term_print("mwpm: not enough memory"); return 0; }
    if (vfs_read(MWPM_INDEX, buf, MWPM_INDEX_MAX, len, 0) != 0) { term_print("mwpm: no list yet: mwpm update"); kfree(buf); return 0; }
    return buf;
}

/* The entry of package `name` in the saved index. */
static int find(const char *name, mwpm_pkg_t *out) {
    u32 len = 0, i = 0; int found = 0;
    u8 *buf = load_index(&len);
    if (!buf) return 0;
    for (; name[i] && i < sizeof want.name - 1; i++) want.name[i] = name[i];
    want.name[i] = 0;
    mwpm_index_each((const char *)buf, len, pick, &found);
    kfree(buf);
    if (found) *out = want;
    return found;
}

/* The k-th name of a space separated list, 0 when there is none. */
static int word(const char *list, int k, char *out, u32 cap) {
    u32 n = 0;
    for (; *list && k; list++) if (*list == ' ') k--;
    while (*list && *list != ' ' && n + 1 < cap) out[n++] = *list++;
    out[n] = 0;
    return n > 0;
}

/* Puts `name` on the queue behind everything it depends on, unless that version is installed. 0 = not possible (a line says why). */
static int plan(const char *name, int depth) {
    mwpm_pkg_t p; char version[16], file[32], dep[32]; u32 n = 0;
    while (name[n]) n++;
    if (!mwpm_name_ok(name) || n > MWPM_NAME_MAX) { say("mwpm: not a package name: ", name, ""); return 0; }
    for (int i = 0; i < queued; i++) if (term_streq(queue[i], name)) return 1;
    if (!find(name, &p)) { say("mwpm: no package called ", name, ""); return 0; }
    if (installed(name, version, file) && !mwpm_newer(p.version, version)) return 1;
    int big = p.nfiles < 0;
    for (int k = 0; k < p.nfiles; k++) big |= p.files[k].size > MWPM_PKG_MAX;
    if (big || !mwpm_file_ok(p.file) || !p.size || p.size > MWPM_PKG_MAX) { say("mwpm: unusable list entry: ", name, ""); return 0; }
    if (depth > 4) { term_print("mwpm: dependencies go in a circle"); return 0; }
    for (int k = 0; word(p.deps, k, dep, sizeof dep); k++) if (!plan(dep, depth + 1)) return 0;
    if (queued == MWPM_QUEUE) { term_print("mwpm: too many packages at once"); return 0; }
    for (u32 i = 0; i <= n; i++) queue[queued][i] = name[i];
    queued++;
    return 1;
}

/* Starts the download of queue[at], if there is one. */
static void next(void) {
    if (at >= queued) return;
    int keep = term_sel; term_sel = mp_owner;
    if (find(queue[at], &want)) {
        mp_installing = 1; step = 0;
        say("mwpm: downloading ", want.name, " ...");
        fetch_step();
    }
    term_sel = keep;
}

static void install(const char *name) {
    if (!ready("install")) return;
    queued = at = 0;
    if (!plan(name, 0)) return;
    if (!queued) { say("mwpm: ", name, " is installed already"); return; }
    mp_owner = term_sel;
    next();
}

/* The names of the installed packages the index knows, up to MWPM_QUEUE of those that `keep` says yes to. */
typedef struct { const char *dependency; char names[MWPM_QUEUE][MWPM_NAME_MAX + 1]; int n; } scan_t;
static void scan(const mwpm_pkg_t *p, void *ctx) {
    scan_t *s = ctx; char version[16], file[32], dep[32]; u32 i = 0;
    while (p->name[i]) i++;
    if (i > MWPM_NAME_MAX || s->n == MWPM_QUEUE || !installed(p->name, version, file)) return;
    if (s->dependency) {
        int uses = 0;
        for (int k = 0; word(p->deps, k, dep, sizeof dep); k++) uses |= term_streq(dep, s->dependency);
        if (!uses) return;
    } else if (!mwpm_newer(p->version, version)) return;
    for (u32 c = 0; c <= i; c++) s->names[s->n][c] = p->name[c];
    s->n++;
}

static int scan_index(scan_t *s, const char *dependency) {
    u32 len = 0;
    u8 *buf = load_index(&len);
    if (!buf) return 0;
    s->dependency = dependency; s->n = 0;
    mwpm_index_each((const char *)buf, len, scan, s);
    kfree(buf);
    return 1;
}

static void upgrade(const char *name) {
    static scan_t s;
    if (!ready("upgrade")) return;
    queued = at = 0;
    if (name[0]) {
        char version[16], file[32];
        if (!mwpm_name_ok(name) || !installed(name, version, file)) { say("mwpm: not installed: ", name, ""); return; }
        if (!plan(name, 0)) return;
    } else {
        if (!scan_index(&s, 0)) return;
        for (int i = 0; i < s.n; i++) if (!plan(s.names[i], 0)) return;
    }
    if (!queued) { term_print("mwpm: nothing to upgrade"); return; }
    mp_owner = term_sel;
    next();
}

static void remove_package(const char *name) {
    char version[16], file[32], dir[64], path[96], rec[64];
    if (!term_is_root) { term_print("mwpm: remove needs root (type root first)"); return; }
    if (!mwpm_name_ok(name) || !installed(name, version, file)) { say("mwpm: not installed: ", name, ""); return; }
    static scan_t s;
    if (scan_index(&s, name) && s.n) { say("mwpm: needed by ", s.names[0], ", not removed"); return; }
    path3(dir, sizeof dir, "/progs/", name, ""); path3(path, sizeof path, dir, "/", file); path3(rec, sizeof rec, MWPM_DB, "/", name);
    int was = vfs_priv; vfs_priv = 1;
    remove_extras(name, 0);
    vfs_rm(path); vfs_rm(dir);                                     /* the folder stays if something else was put there */
    int e = vfs_rm(rec);
    vfs_priv = was;
    refresh_programs();
    say(e ? "mwpm: could not remove " : "mwpm: removed ", name, "");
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
    u32 len = 0;
    u8 *buf = load_index(&len);
    if (!buf) return;
    ask_t a = { word, 0, info };
    if (mwpm_index_each((const char *)buf, len, show, &a) < 0) term_print("mwpm: damaged list: mwpm update");
    else if (!a.found) say("mwpm: ", info ? "no package called " : "nothing matches ", word);
    kfree(buf);
}

void term_cmd_mwpm(const char *op, const char *arg) {
    if (term_streq(op, "update")) update();
    else if (term_streq(op, "search")) query(arg, 0);
    else if (term_streq(op, "info") && arg[0]) query(arg, 1);
    else if (term_streq(op, "install") && arg[0]) install(arg);
    else if (term_streq(op, "remove") && arg[0]) remove_package(arg);
    else if (term_streq(op, "upgrade")) upgrade(arg);
    else {
        term_print("mwpm update       - get the list (root)");   /* short: the shell's window is narrow */
        term_print("mwpm search [word]");
        term_print("mwpm info <name>");
        term_print("mwpm install <name>   (root)");
        term_print("mwpm remove <name>    (root)");
        term_print("mwpm upgrade [name]   (root)");
    }
}
