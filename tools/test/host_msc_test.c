/* SPDX-License-Identifier: GPL-3.0-only */
/* host_msc_test.c -- the USB mass storage class driver (src/drivers/bus/usb/msc.c) against a FAKE Bulk-Only device on the build host.
 * The fake sits where the host controller would: it implements usb_bulk(), usb_clear_halt() and usb_class_request(), speaks the CBW / data / CSW
 * protocol with a disk in memory and can misbehave on request (stall, wrong tag, phase error, a failed command, not ready, write protected).
 * tools/test/run_host_msc.sh builds and runs it with ASan/UBSan. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "kernel/types.h"
#define IO_H            /* the port I/O header would pull in inline assembly; the drivers below only need these names to exist */
static char logbuf[4096]; static int loglen;                /* what the kernel wrote to the serial port (COM1, 0x3F8) */
static inline void outb(u16 p, u8 v) { if (p == 0x3F8 && loglen < (int)sizeof logbuf - 1) { logbuf[loglen++] = (char)v; logbuf[loglen] = 0; } }
static inline u8 inb(u16 p) { return p == 0x3FD ? 0x20 : 0; }          /* the line status register: the transmitter is always ready */
static inline void outw(u16 p, u16 v) { (void)p; (void)v; }
static inline u16 inw(u16 p) { (void)p; return 0; }
static inline void outl(u16 p, u32 v) { (void)p; (void)v; }
static inline u32 inl(u16 p) { (void)p; return 0; }
static inline void io_wait(void) {}

/* ---- the kernel pieces msc.c uses: a delay and the disk-table flag (the log is the serial port above) ---- */
static u32 slept_ms;
void delay_ms(u32 ms) { slept_ms += ms; }
int st_scanned = 0;

#include "../../src/drivers/bus/usb/usb.c"        /* usb_devs[], usb_mbuf, usb_cbw, usb_csw */

/* ---- the fake Bulk-Only device ---- */
#define NFAKE 6
typedef struct {
    u8 *disk; u32 sectors, bsize; u8 ptype;
    int not_ready_for;                 /* TEST UNIT READY fails this many times (CHECK CONDITION, NOT READY) */
    int never_ready, write_protected;
    int stall_data_in_once;            /* the next IN data stage stalls and the command then fails */
    int bad_tag_once, phase_error_once, short_csw_once;
    int fail_read_once;                /* the next READ(10) fails with a UNIT ATTENTION and no data */
    /* protocol state */
    int phase;                         /* 0 idle (a CBW is next), 1 data in, 2 data out, 3 status */
    u32 tag, dlen; u8 cdb[16]; u8 status, sense;
    u8 data[16384]; u32 data_len;
    int halted_in, halted_out;
    /* what happened, for the checks */
    int n_cmds, n_read10, n_write10, n_inquiry, n_tur, n_sense, n_resets, n_clear_in, n_clear_out;
    u32 last_tag, last_dlen; u8 last_flags, last_cdb_len, last_cdb[16];
    u32 tags_seen[64]; int ntags;
} fake_t;
static fake_t fk[NFAKE];
static fake_t *fake_of(usb_dev_t *d) { return &fk[d - usb_devs]; }

static u32 be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
static void put_be32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static u32 le32(const u8 *p) { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }

static void run_cmd(fake_t *f, u32 dlen) {
    f->status = 0; f->data_len = 0; f->phase = 3;
    const u8 *c = f->cdb;
    switch (c[0]) {
    case 0x12: {                                       /* INQUIRY */
        f->n_inquiry++; memset(f->data, 0, 36);
        f->data[0] = f->ptype; f->data[1] = 0x80;
        memcpy(f->data + 8, "TESTV   ", 8); memcpy(f->data + 16, "DISK 9000       ", 16); memcpy(f->data + 32, "1.0 ", 4);
        f->data_len = dlen < 36 ? dlen : 36; f->phase = 1; break; }
    case 0x00:                                         /* TEST UNIT READY */
        f->n_tur++;
        if (f->never_ready || f->n_tur <= f->not_ready_for) { f->status = 1; f->sense = 2; }
        break;
    case 0x03:                                         /* REQUEST SENSE */
        f->n_sense++; memset(f->data, 0, 18); f->data[0] = 0x70; f->data[2] = f->sense; f->data[7] = 10; f->sense = 0;
        f->data_len = dlen < 18 ? dlen : 18; f->phase = 1; break;
    case 0x25:                                         /* READ CAPACITY(10) */
        put_be32(f->data, f->sectors - 1); put_be32(f->data + 4, f->bsize); f->data_len = 8; f->phase = 1; break;
    case 0x28: {                                       /* READ(10) */
        u32 lba = be32(c + 2), n = ((u32)c[7] << 8) | c[8];
        f->n_read10++;
        if (f->fail_read_once) { f->fail_read_once = 0; f->status = 1; f->sense = 6; f->halted_in = 1; f->phase = 1; break; }     /* no data: the IN endpoint stalls (BOT 6.7.2) */
        if (lba + n > f->sectors || n * 512u > sizeof f->data) { f->status = 1; f->sense = 5; break; }
        memcpy(f->data, f->disk + (size_t)lba * 512u, (size_t)n * 512u); f->data_len = n * 512u; f->phase = 1; break; }
    case 0x2A: {                                       /* WRITE(10) */
        u32 lba = be32(c + 2), n = ((u32)c[7] << 8) | c[8];
        f->n_write10++;
        if (lba + n > f->sectors) { f->status = 1; f->sense = 5; break; }
        f->phase = 2; break; }
    default: f->status = 1; f->sense = 5; break;       /* ILLEGAL REQUEST */
    }
}

int usb_bulk(usb_dev_t *d, int in, void *buf, u32 len) {
    fake_t *f = fake_of(d);
    if (!in && f->phase == 0) {                        /* the Command Block Wrapper */
        if (len != 31 || le32(buf) != 0x43425355u) return -1;
        const u8 *w = buf;
        f->tag = le32(w + 4); f->dlen = le32(w + 8);
        f->last_tag = f->tag; f->last_dlen = f->dlen; f->last_flags = w[12]; f->last_cdb_len = w[14];
        memcpy(f->cdb, w + 15, 16); memcpy(f->last_cdb, w + 15, 16);
        if (f->ntags < 64) f->tags_seen[f->ntags++] = f->tag;
        f->n_cmds++;
        run_cmd(f, f->dlen);
        return 31;
    }
    if (f->phase == 1 && in) {                         /* data in */
        if (f->stall_data_in_once) { f->stall_data_in_once = 0; f->halted_in = 1; f->phase = 3; f->status = 1; f->sense = 6; return -2; }
        if (f->halted_in) { f->phase = 3; return -2; }
        u32 n = len < f->data_len ? len : f->data_len;
        memcpy(buf, f->data, n); f->phase = 3; return (int)n;
    }
    if (f->phase == 2 && !in) {                        /* data out (the WRITE(10) payload) */
        u32 lba = be32(f->cdb + 2), n = ((u32)f->cdb[7] << 8) | f->cdb[8];
        if (len != n * 512u) return -1;
        if (f->write_protected) { f->status = 1; f->sense = 7; }
        else memcpy(f->disk + (size_t)lba * 512u, buf, len);
        f->phase = 3; return (int)len;
    }
    if (f->phase == 3 && in) {                         /* the Command Status Wrapper */
        if (f->halted_in) return -2;
        if (len < 13) return -1;
        u8 *w = buf; memset(w, 0, 13);
        w[0] = 'U'; w[1] = 'S'; w[2] = 'B'; w[3] = 'S';
        u32 tag = f->tag; if (f->bad_tag_once) { f->bad_tag_once = 0; tag++; }
        w[4] = (u8)tag; w[5] = (u8)(tag >> 8); w[6] = (u8)(tag >> 16); w[7] = (u8)(tag >> 24);
        w[12] = f->status; if (f->phase_error_once) { f->phase_error_once = 0; w[12] = 2; }
        f->phase = 0;
        if (f->short_csw_once) { f->short_csw_once = 0; return 7; }
        return 13;
    }
    return -1;                                         /* anything else is a host that lost its place */
}
void usb_clear_halt(usb_dev_t *d, int in) { fake_t *f = fake_of(d); if (in) { f->halted_in = 0; f->n_clear_in++; } else { f->halted_out = 0; f->n_clear_out++; } }
int usb_class_request(usb_dev_t *d, u8 bm, u8 req, u16 val, u16 idx) {
    (void)val; (void)idx; fake_t *f = fake_of(d);
    if (bm == 0x21 && req == 0xFF) { f->n_resets++; f->phase = 0; f->halted_in = f->halted_out = 0; return 0; }
    return -1;
}

#include "../../src/drivers/bus/usb/msc.c"

static int checks, failures;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static u8 *mkdisk(u32 sectors) {
    u8 *p = malloc((size_t)sectors * 512u);
    for (u32 s = 0; s < sectors; s++) for (u32 i = 0; i < 512; i++) p[(size_t)s * 512 + i] = (u8)(s * 7u + i * 3u + (s >> 8));
    return p;
}
static usb_dev_t *plug(int i, u32 sectors) {
    usb_dev_t *d = &usb_devs[i]; memset(d, 0, sizeof *d);
    d->present = 1; d->hc = 0; d->iface = 0; d->bin = 1; d->bout = 2; d->bmps = 512;
    fake_t *f = &fk[i]; free(f->disk); memset(f, 0, sizeof *f);
    f->disk = mkdisk(sectors); f->sectors = sectors; f->bsize = 512; f->ptype = 0;
    return d;
}
static int sector_is(const u8 *disk, u32 s, const u8 *got) { return memcmp(disk + (size_t)s * 512u, got, 512) == 0; }
static void unplug_all(void) {
    for (int i = 0; i < MSC_MAX_DEVS; i++) msc_devs[i].present = 0;
    for (int i = 0; i < USB_MAX_DEVS; i++) usb_devs[i].present = usb_devs[i].msc = 0;
    for (int i = 0; i < NFAKE; i++) free(fk[i].disk);
    memset(fk, 0, sizeof fk);
    msc_cache_dev = -1;
}

int main(void) {
    u8 buf[512];

    /* ---- attach: INQUIRY, TEST UNIT READY, READ CAPACITY ---- */
    st_scanned = 1;
    usb_dev_t *d = plug(0, 1003);                       /* 1003 sectors: not a multiple of the 8-sector read window */
    CHECK(msc_attach(d) == 1, "a healthy disk attaches");
    CHECK(msc_devs[0].present && msc_devs[0].sectors == 1003 && d->msc == 1, "its size is READ CAPACITY + 1 (%u)", msc_devs[0].sectors);
    CHECK(strcmp(msc_devs[0].model, "TESTV DISK 9000") == 0, "the model is vendor + product without the blanks: \"%s\"", msc_devs[0].model);
    CHECK(st_scanned == 0, "a new drive makes the disk list stale (the next scan sees it)");
    CHECK(fk[0].n_inquiry == 1 && fk[0].n_tur == 1 && fk[0].n_cmds == 3, "three commands to attach (%d)", fk[0].n_cmds);
    CHECK(strstr(logbuf, "usb1: TESTV DISK 9000, 1003 sectors") != 0, "the log names the drive");

    /* ---- the wrappers on the wire ---- */
    fake_t *f = &fk[0];
    CHECK(f->last_flags == 0x80 && f->last_cdb[0] == 0x25 && f->last_cdb_len == 10 && f->last_dlen == 8, "READ CAPACITY(10): IN, 8 bytes, a 10-byte CDB");
    {
        int ok = 1; for (int i = 1; i < f->ntags; i++) if (f->tags_seen[i] != f->tags_seen[i - 1] + 1) ok = 0;
        CHECK(ok && f->ntags == 3, "every command carries the next tag");
    }
    CHECK(msc_read(0, 13, buf) == 1 && sector_is(f->disk, 13, buf), "sector 13 reads back");
    CHECK(f->last_cdb[0] == 0x28 && f->last_flags == 0x80 && be32(f->last_cdb + 2) == 8 && f->last_cdb[7] == 0 && f->last_cdb[8] == 8 && f->last_dlen == 4096,
          "READ(10) asks for the whole window: lba 8, 8 sectors, 4096 bytes IN (lba %u, count %u)", be32(f->last_cdb + 2), f->last_cdb[8]);

    /* ---- the 8-sector window is the cache ---- */
    int before = f->n_read10;
    int all = 1;
    for (u32 s = 8; s < 16; s++) { if (!(msc_read(0, s, buf) == 1 && sector_is(f->disk, s, buf))) all = 0; }
    CHECK(all && f->n_read10 == before, "the other seven sectors of the window cost no command");
    CHECK(msc_read(0, 16, buf) == 1 && f->n_read10 == before + 1 && sector_is(f->disk, 16, buf), "the next window is one more READ(10)");
    CHECK(msc_read(0, 5, buf) == 1 && f->n_read10 == before + 2 && sector_is(f->disk, 5, buf), "going back to an earlier window fetches it again");
    CHECK(msc_read(0, 1002, buf) == 1 && sector_is(f->disk, 1002, buf) && f->last_cdb[8] == 3 && be32(f->last_cdb + 2) == 1000,
          "the last window is short: sectors 1000..1002 (count %u)", f->last_cdb[8]);
    CHECK(msc_read(0, 1003, buf) == 0 && msc_read(0, 0xFFFFFFFFu, buf) == 0, "reading past the end fails without a command");
    CHECK(msc_read(1, 0, buf) == 0 && msc_read(-1, 0, buf) == 0 && msc_read(MSC_MAX_DEVS, 0, buf) == 0, "no such drive");

    /* ---- every sector of a 64 KB stretch, in order and backwards ---- */
    {
        int bad = 0;
        for (u32 s = 0; s < 128; s++) if (!(msc_read(0, s, buf) && sector_is(f->disk, s, buf))) bad++;
        for (u32 s = 128; s-- > 0; ) if (!(msc_read(0, s, buf) && sector_is(f->disk, s, buf))) bad++;
        CHECK(bad == 0, "256 sequential reads return the right bytes (%d wrong)", bad);
    }

    /* ---- writes: one sector, the cache is dropped ---- */
    {
        u8 w[512]; for (int i = 0; i < 512; i++) w[i] = (u8)(0xA5 ^ i);
        msc_read(0, 40, buf);                                              /* window 40..47 is cached */
        int ok = msc_write(0, 41, w);
        CHECK(ok == 1 && memcmp(f->disk + 41 * 512, w, 512) == 0, "a written sector reaches the disk");
        CHECK(f->last_cdb[0] == 0x2A && f->last_flags == 0x00 && f->last_dlen == 512 && be32(f->last_cdb + 2) == 41, "WRITE(10): OUT, one sector, lba 41");
        CHECK(msc_read(0, 41, buf) == 1 && memcmp(buf, w, 512) == 0, "reading it back gives the new data, not the cached old one");
        CHECK(msc_read(0, 42, buf) == 1 && sector_is(f->disk, 42, buf), "its neighbours are untouched");
        CHECK(msc_write(0, 1003, w) == 0, "writing past the end fails");
        CHECK(msc_write(0, 1002, w) == 1 && memcmp(f->disk + 1002 * 512, w, 512) == 0, "the last sector can be written");
    }

    /* ---- recovery ---- */
    f->stall_data_in_once = 1;
    {
        int r0 = f->n_resets, c0 = f->n_clear_in;
        CHECK(msc_read(0, 200, buf) == 1 && sector_is(f->disk, 200, buf), "a stalled data stage is cleared and the read is retried");
        CHECK(f->n_clear_in == c0 + 1 && f->n_resets == r0 && f->n_sense >= 1, "...by clearing the halt and asking REQUEST SENSE, no reset needed");
    }
    f->fail_read_once = 1;
    CHECK(msc_read(0, 300, buf) == 1 && sector_is(f->disk, 300, buf), "a UNIT ATTENTION on the first READ(10) is cleared by the sense and the read repeated");
    {
        int r0 = f->n_resets;
        f->bad_tag_once = 1;
        CHECK(msc_read(0, 400, buf) == 0, "a status wrapper with the wrong tag fails the read");
        CHECK(f->n_resets == r0 + 1 && f->phase == 0, "...and runs the Bulk-Only reset");
        CHECK(msc_read(0, 400, buf) == 1 && sector_is(f->disk, 400, buf), "the drive works again right after");
        f->phase_error_once = 1; r0 = f->n_resets;
        CHECK(msc_read(0, 500, buf) == 0 && f->n_resets == r0 + 1, "a phase error resets the drive");
        CHECK(msc_read(0, 500, buf) == 1 && sector_is(f->disk, 500, buf), "and it recovers");
        f->short_csw_once = 1; r0 = f->n_resets;
        CHECK(msc_read(0, 600, buf) == 0 && f->n_resets == r0 + 1, "a status wrapper that is too short resets the drive");
        CHECK(msc_read(0, 600, buf) == 1, "and it recovers");
    }
    f->write_protected = 1;
    {
        u8 w[512] = { 1, 2, 3 }; int c0 = f->n_write10;
        CHECK(msc_write(0, 70, w) == 0 && f->n_write10 == c0 + 1, "a write-protected disk refuses once and is not retried");
        CHECK(memcmp(f->disk + 70 * 512, w, 512) != 0, "nothing was written");
        CHECK(msc_read(0, 70, buf) == 1, "reading it is fine");
    }
    f->write_protected = 0;

    /* ---- unplug ---- */
    st_scanned = 1;
    msc_detach(d);
    CHECK(!msc_devs[0].present && d->msc == 0 && st_scanned == 0, "detach frees the slot and makes the disk list stale");
    CHECK(msc_read(0, 1, buf) == 0 && msc_write(0, 1, buf) == 0, "an unplugged drive reads and writes nothing");
    unplug_all();

    /* ---- drives that are not usable ---- */
    d = plug(1, 100); fk[1].not_ready_for = 3; slept_ms = 0;
    CHECK(msc_attach(d) == 1 && fk[1].n_tur == 4 && slept_ms >= 300 && fk[1].n_sense == 3, "a drive that needs a moment: TEST UNIT READY until it says yes (%d tries, %u ms)", fk[1].n_tur, slept_ms);
    unplug_all();
    d = plug(1, 100); fk[1].never_ready = 1;
    CHECK(msc_attach(d) == 0 && !msc_devs[0].present && d->msc == 0 && fk[1].n_tur == 25, "a drive that never gets ready is given up after 25 tries");
    unplug_all();
    d = plug(1, 100); fk[1].bsize = 2048;
    CHECK(msc_attach(d) == 0 && !msc_devs[0].present, "2048-byte blocks are refused");
    unplug_all();
    d = plug(1, 100); fk[1].ptype = 5;
    CHECK(msc_attach(d) == 0 && !msc_devs[0].present && strstr(logbuf, "not a disk") != 0, "an optical drive (peripheral type 5) is not taken for a disk");
    unplug_all();
    d = plug(1, 100); fk[1].ptype = 0x0E;
    CHECK(msc_attach(d) == 1, "a reduced block command disk (type 0x0E) is a disk");
    unplug_all();

    /* ---- the table: MSC_MAX_DEVS drives, then a refusal ---- */
    {
        int ok = 1;
        for (int i = 0; i < MSC_MAX_DEVS; i++) { d = plug(i, 64 + (u32)i); if (!msc_attach(d)) ok = 0; }
        CHECK(ok, "%d drives attach", MSC_MAX_DEVS);
        d = plug(MSC_MAX_DEVS, 64);
        CHECK(msc_attach(d) == 0 && d->msc == 0, "one more than the table holds is refused");
        int distinct = 1;
        for (int i = 0; i < MSC_MAX_DEVS; i++) { u8 b[512]; if (!(msc_read(i, (u32)i, b) && sector_is(fk[i].disk, (u32)i, b))) distinct = 0; }
        CHECK(distinct, "each drive reads its own data (the cache is per drive)");
        u8 b[512];
        int reads_before = fk[0].n_read10;
        msc_read(0, 3, b); msc_read(1, 3, b); msc_read(0, 3, b);
        CHECK(fk[0].n_read10 == reads_before + 1 || fk[0].n_read10 == reads_before + 2, "alternating between two drives refetches at most once per switch (%d)", fk[0].n_read10 - reads_before);
        msc_detach(&usb_devs[1]);
        CHECK(!msc_devs[1].present && msc_devs[0].present && msc_devs[2].present, "removing one drive leaves the others");
        d = plug(5, 64);
        CHECK(msc_attach(d) == 1 && msc_devs[1].present && msc_devs[1].dev == 5, "the freed slot is reused (usb2 again)");
    }

    unplug_all();
    printf("msc: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
