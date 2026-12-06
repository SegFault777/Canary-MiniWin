/* SPDX-License-Identifier: GPL-3.0-only */
/* msc.c -- the definitions of drivers/bus/usb/msc.h: USB mass storage over the Bulk-Only Transport. */
#include "drivers/bus/usb/msc.h"
#include "drivers/bus/usb/usb.h"
#include "arch/i386/cpu/delay.h"
#include "drivers/storage/blk.h"          /* st_scanned: a drive came or went, so the disk list must be made again */
#include "drivers/serial/serial.h"
#include "kernel/types.h"

msc_dev_t msc_devs[MSC_MAX_DEVS];

#define CBW_SIG 0x43425355u         /* "USBC" */
#define CSW_SIG 0x53425355u         /* "USBS" */
#define CBW_LEN 31
#define CSW_LEN 13

#define BOT_OK     0                /* the command passed */
#define BOT_FAILED 1                /* the device says the command failed: ask REQUEST SENSE */
#define BOT_ERROR  (-1)             /* the transport broke (and has been reset): the command did not run, or nobody can tell */

static u32 msc_tag = 0x4D570000u;   /* "MW" in the top half; every command gets the next number */
static int msc_cache_dev = -1;      /* the 8-sector window at the start of usb_mbuf belongs to this drive ... */
static u32 msc_cache_win = 0;       /* ... and starts at this LBA (-1 drive = nothing cached) */

static void put32le(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static u32  get32le(const u8 *p)  { return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24); }
static void put32be(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static u32  get32be(const u8 *p)  { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3]; }

/* Bulk-Only Mass Storage Reset (class request 0xFF to the interface), then clear the halt of both endpoints: the way out of a phase error. */
static void bot_reset(usb_dev_t *d) {
    usb_log("mass storage: Bulk-Only reset");
    usb_class_request(d, 0x21, 0xFF, 0, d->iface);
    delay_ms(10);
    usb_clear_halt(d, 1);
    usb_clear_halt(d, 0);
}

/* One command. The data stage uses usb_mbuf: for an OUT command the caller has put the data there, for an IN command it is there afterwards.
 * `got` (may be 0) is told how many bytes of data really moved. */
static int bot_cmd(usb_dev_t *d, const u8 *cdb, int cdb_len, int in, u32 dlen, u32 *got) {
    msc_cache_dev = -1;                                         /* usb_mbuf is about to be overwritten */
    u32 tag = ++msc_tag;
    usb_zero(usb_cbw, 32);
    put32le(usb_cbw + 0, CBW_SIG); put32le(usb_cbw + 4, tag); put32le(usb_cbw + 8, dlen);
    usb_cbw[12] = in ? 0x80 : 0x00; usb_cbw[13] = 0; usb_cbw[14] = (u8)cdb_len;
    for (int i = 0; i < cdb_len && i < 16; i++) usb_cbw[15 + i] = cdb[i];
    if (got) *got = 0;

    int r = usb_bulk(d, 0, usb_cbw, CBW_LEN);                   /* 1. the command */
    if (r != CBW_LEN) { if (r == -2) usb_clear_halt(d, 0); bot_reset(d); return BOT_ERROR; }

    if (dlen) {                                                 /* 2. the data */
        r = usb_bulk(d, in, usb_mbuf, dlen);
        if (r == -2) usb_clear_halt(d, in);                     /* a short or refused transfer: the status stage still follows */
        else if (r < 0) { bot_reset(d); return BOT_ERROR; }
        else if (got) *got = (u32)r;
    }

    usb_zero(usb_csw, 16);                                      /* 3. the status */
    r = usb_bulk(d, 1, usb_csw, CSW_LEN);
    if (r == -2) { usb_clear_halt(d, 1); r = usb_bulk(d, 1, usb_csw, CSW_LEN); }
    if (r != CSW_LEN || get32le(usb_csw) != CSW_SIG || get32le(usb_csw + 4) != tag) { bot_reset(d); return BOT_ERROR; }
    u8 st = usb_csw[12];
    if (st == 0) return BOT_OK;
    if (st == 1) return BOT_FAILED;
    bot_reset(d);                                               /* 2 = phase error (or garbage) */
    return BOT_ERROR;
}

/* SCSI: what went wrong? Returns the sense key (0 = none), or -1 if even that failed. */
static int scsi_sense(usb_dev_t *d) {
    static const u8 cdb[6] = { 0x03, 0, 0, 0, 18, 0 };
    u32 got = 0;
    if (bot_cmd(d, cdb, 6, 1, 18, &got) != BOT_OK || got < 3) return -1;
    return usb_mbuf[2] & 15;
}

static int scsi_tur(usb_dev_t *d) {
    static const u8 cdb[6] = { 0, 0, 0, 0, 0, 0 };
    return bot_cmd(d, cdb, 6, 0, 0, 0);
}

/* the drive may need a moment after it is plugged in (spin-up, a card reader reading its card): TEST UNIT READY until it says yes */
static int scsi_wait_ready(usb_dev_t *d) {
    for (int i = 0; i < 25; i++) {
        int r = scsi_tur(d);
        if (r == BOT_OK) return 1;
        if (r == BOT_FAILED) scsi_sense(d);                      /* clears the "just reset" / "becoming ready" condition */
        delay_ms(100);
    }
    return 0;
}

static int scsi_rw(usb_dev_t *d, int write, u32 lba, u32 count) {
    u8 cdb[10] = { write ? 0x2A : 0x28, 0, 0, 0, 0, 0, 0, (u8)(count >> 8), (u8)count, 0 };
    put32be(cdb + 2, lba);
    u32 got = 0;
    int r = bot_cmd(d, cdb, 10, !write, count * 512u, &got);
    if (r == BOT_OK && got != count * 512u && !write) r = BOT_ERROR;       /* a short read that "passed" is still wrong */
    return r;
}

int msc_attach(usb_dev_t *d) {
    int slot = -1;
    for (int i = 0; i < MSC_MAX_DEVS; i++) if (!msc_devs[i].present) { slot = i; break; }
    if (slot < 0) { usb_log("mass storage: too many drives, this one is ignored"); return 0; }

    static const u8 inq[6] = { 0x12, 0, 0, 0, 36, 0 };
    u32 got = 0; int r = BOT_ERROR;
    for (int i = 0; i < 3 && r != BOT_OK; i++) { r = bot_cmd(d, inq, 6, 1, 36, &got); if (r != BOT_OK) delay_ms(50); }
    if (r != BOT_OK || got < 36) { usb_log("mass storage: INQUIRY failed"); return 0; }
    u8 ptype = usb_mbuf[0] & 0x1F;
    msc_dev_t *m = &msc_devs[slot];
    int n = 0;
    for (int i = 8; i < 36 && n < 40; i++) {                    /* 8 bytes vendor, 16 product, 4 revision: the first two are the name */
        char c = (char)usb_mbuf[i];
        if (i >= 32) break;
        if (c < 32 || c > 126) c = ' ';
        if (c == ' ' && (n == 0 || m->model[n - 1] == ' ')) continue;       /* no leading or doubled blanks */
        m->model[n++] = c;
    }
    while (n > 0 && m->model[n - 1] == ' ') n--;
    m->model[n] = 0;
    if (!n) { const char *g = "USB drive"; while (g[n]) { m->model[n] = g[n]; n++; } m->model[n] = 0; }
    if (ptype != 0 && ptype != 0x0E) {                          /* 0 = direct access (disk, flash drive), 0x0E = RBC; no tapes, no optical discs yet */
        usb_log_hex("mass storage: not a disk, SCSI peripheral type ", ptype);
        return 0;
    }
    if (!scsi_wait_ready(d)) { usb_log("mass storage: the drive never became ready"); return 0; }

    static const u8 cap[10] = { 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    r = bot_cmd(d, cap, 10, 1, 8, &got);
    if (r == BOT_FAILED) { scsi_sense(d); r = bot_cmd(d, cap, 10, 1, 8, &got); }
    if (r != BOT_OK || got < 8) { usb_log("mass storage: READ CAPACITY failed"); return 0; }
    u32 last = get32be(usb_mbuf), bsize = get32be(usb_mbuf + 4);
    if (bsize != 512) { usb_log_hex("mass storage: block size is not 512: ", bsize); return 0; }
    m->sectors = last == 0xFFFFFFFFu ? last : last + 1u;
    m->present = 1; m->dev = (u8)(d - usb_devs);
    d->msc = 1;
    st_scanned = 0;                                             /* the next `part list` / Files / installer scan sees the new drive */
    serial_puts("[USB] mass storage usb"); serial_put_dec((u32)slot + 1); serial_puts(": "); serial_puts(m->model);
    serial_puts(", "); serial_put_dec(m->sectors); serial_puts(" sectors\n");
    return 1;
}

void msc_detach(usb_dev_t *d) {
    for (int i = 0; i < MSC_MAX_DEVS; i++)
        if (msc_devs[i].present && &usb_devs[msc_devs[i].dev] == d) {
            msc_devs[i].present = 0;
            if (msc_cache_dev == i) msc_cache_dev = -1;
            usb_log("mass storage: drive removed");
            st_scanned = 0;
        }
    d->msc = 0;
}

int msc_read(int idx, u32 lba, void *buf) {
    if (idx < 0 || idx >= MSC_MAX_DEVS || !msc_devs[idx].present) return 0;
    msc_dev_t *m = &msc_devs[idx];
    if (lba >= m->sectors) return 0;
    usb_dev_t *d = &usb_devs[m->dev];
    if (!d->present || !d->msc) return 0;
    u32 win = lba & ~7u;
    if (!(msc_cache_dev == idx && msc_cache_win == win)) {
        u32 cnt = m->sectors - win < 8u ? m->sectors - win : 8u;
        int r = scsi_rw(d, 0, win, cnt);
        if (r == BOT_FAILED) { scsi_sense(d); r = scsi_rw(d, 0, win, cnt); }        /* a unit attention (media changed, reset) clears on the first sense */
        if (r != BOT_OK) return 0;
        msc_cache_dev = idx; msc_cache_win = win;
    }
    const u8 *src = usb_mbuf + (lba - win) * 512u; u8 *dst = (u8 *)buf;
    for (int i = 0; i < 512; i++) dst[i] = src[i];
    return 1;
}

int msc_write(int idx, u32 lba, const void *buf) {
    if (idx < 0 || idx >= MSC_MAX_DEVS || !msc_devs[idx].present) return 0;
    msc_dev_t *m = &msc_devs[idx];
    if (lba >= m->sectors) return 0;
    usb_dev_t *d = &usb_devs[m->dev];
    if (!d->present || !d->msc) return 0;
    for (int tries = 0; tries < 2; tries++) {
        const u8 *src = (const u8 *)buf;
        for (int i = 0; i < 512; i++) usb_mbuf[i] = src[i];                          /* bot_cmd drops the cache; the data is in place before it runs */
        int r = scsi_rw(d, 1, lba, 1);
        if (r == BOT_OK) return 1;
        if (r == BOT_FAILED) { int k = scsi_sense(d); if (k == 7) return 0; }          /* 7 = DATA PROTECT: a write-protected stick; retrying will not help */
        else return 0;
    }
    return 0;
}
