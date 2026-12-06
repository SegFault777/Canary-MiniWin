/* SPDX-License-Identifier: GPL-3.0-only */
/* host_ehci_test.c -- the EHCI driver (src/drivers/bus/usb/ehci.c) against a FAKE EHCI controller and a fake USB device, on the build host.
 *
 * The fake controller is the part that matters. It is not a stand-in for usb_bulk(): it is the hardware. It keeps the operational registers in
 * memory, and every delay_ms() the driver makes lets it run: it walks the asynchronous ring from ASYNCLISTADDR, and for every queue head it
 * loads the next qTD into the overlay, performs ONE transaction per visit, moves the buffer pointer through the qTD's five pages exactly as
 * the specification says (current offset in buffer pointer 0, page index in C_Page), counts the data toggle down the packets, ends an IN qTD
 * early on a short packet and then follows the ALTERNATE pointer, retries a transaction error three times before it halts, and writes the
 * token back into the qTD. So the checks below catch what QEMU cannot: QEMU's EHCI never looks at the data toggle, and a wrong page pointer
 * shows up there only as a wrong byte.
 *
 * The fake device has a control endpoint (GET_DESCRIPTOR style requests), a bulk OUT and a bulk IN endpoint. It ENFORCES the data toggle:
 * a packet with the wrong DATA0/DATA1 is counted in `toggle_errors`, and every scenario ends by asserting that count is still 0.
 * tools/test/run_host_ehci.sh builds it -m32 (the driver treats a pointer as a 32-bit bus address) with ASan/UBSan and runs it. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include "kernel/types.h"
#define IO_H            /* the port I/O header would pull in inline assembly; the drivers below only need these names to exist */
static char logbuf[8192]; static int loglen;                 /* what the kernel wrote to the serial port (COM1, 0x3F8) */
static inline void outb(u16 p, u8 v) { if (p == 0x3F8 && loglen < (int)sizeof logbuf - 1) { logbuf[loglen++] = (char)v; logbuf[loglen] = 0; } }
static inline u8 inb(u16 p) { return p == 0x3FD ? 0x20 : 0; }
static inline void outw(u16 p, u16 v) { (void)p; (void)v; }
static inline u16 inw(u16 p) { (void)p; return 0; }
static inline void outl(u16 p, u32 v) { (void)p; (void)v; }
static inline u32 inl(u16 p) { (void)p; return 0; }
static inline void io_wait(void) {}

static u32 delay_total;                                       /* milliseconds the driver asked to wait */
static void hc_tick(void);
void delay_ms(u32 ms) { delay_total += ms; hc_tick(); }       /* a millisecond is eight micro-frames: the controller gets that long to work */
void pci_enable_bus_mastering(u8 b, u8 s, u8 f) { (void)b; (void)s; (void)f; }

#include "../../src/drivers/bus/usb/usb.c"                    /* usb_hcs[], usb_devs[], usb_cbuf, usb_mbuf */
#include "../../src/drivers/bus/usb/ehci.c"

#define RD(a)  (*(volatile u32 *)(uintptr_t)(a))
#define A(p)   ((u32)(uintptr_t)(p))

static u8 mmio[0x100] __attribute__((aligned(4096)));         /* capability + operational registers */
static u8 dma[0x10000] __attribute__((aligned(4096)));        /* the controller's 64 KB slice */
static u8 arena[0x10000] __attribute__((aligned(4096)));      /* data buffers live here, with guard bytes around them */
static u8 pat[0x10000];                                        /* a recognisable byte pattern */

static int checks, fails;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("  FAIL  line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ================= the fake device ================= */
typedef struct { const u8 *p; u32 n; } fpkt_t;
static struct {
    u8  addr;
    /* control endpoint */
    u8  ctl_resp[256]; u32 ctl_resp_len;
    u8  setup[8]; int ctl_stage; u32 ctl_off, ctl_total; u8 ctl_tog;     /* stage: 0 idle, 1 sending data, 2 status IN comes next, 3 status OUT comes next */
    int n_setups;
    /* bulk OUT (endpoint 2) */
    u8  out_expect; u8 out[0x10000]; u32 out_len; int out_pkts, out_zlps;
    int nak_out, stall_out, err_out;
    /* bulk IN (endpoint 1): a queue of packets, made from messages */
    u8  in_tog; fpkt_t q[256]; int qn, qi;
    int nak_in, stall_in, err_in, never_in;
    int toggle_errors;
} dv;

static void dev_reset(void) {
    memset(&dv, 0, sizeof dv);
    dv.addr = 1;
}
/* A message the device will send over bulk IN: whole packets of `mps`, then (when `zlp_after`, or when the message is empty) a zero-length packet. */
static void dev_say(const u8 *p, u32 len, u32 mps, int zlp_after) {
    for (u32 o = 0; o < len; o += mps) { dv.q[dv.qn].p = p + o; dv.q[dv.qn].n = len - o < mps ? len - o : mps; dv.qn++; }
    if (len == 0 || (zlp_after && len % mps == 0)) { dv.q[dv.qn].p = p; dv.q[dv.qn].n = 0; dv.qn++; }
}

enum { R_ACK, R_NAK, R_STALL, R_ERR };

static int dev_in(u8 ep, u32 mps, u32 hc_dt, u8 *pkt, u32 *n) {
    if (ep == 0) {
        if (dv.ctl_stage == 1) {
            u32 left = dv.ctl_total - dv.ctl_off, k = left < mps ? left : mps;
            if (hc_dt != dv.ctl_tog) { dv.toggle_errors++; return R_ERR; }
            memcpy(pkt, dv.ctl_resp + dv.ctl_off, k); *n = k; dv.ctl_off += k; dv.ctl_tog ^= 1;
            if (dv.ctl_off == dv.ctl_total || k < mps) dv.ctl_stage = 3;
            return R_ACK;
        }
        if (dv.ctl_stage == 2) {                                /* the status stage of a request with no data stage: a zero-length IN, DATA1 */
            if (hc_dt != 1) { dv.toggle_errors++; return R_ERR; }
            *n = 0; dv.ctl_stage = 0; return R_ACK;
        }
        return R_NAK;
    }
    if (ep != 1) return R_NAK;
    if (dv.never_in) return R_NAK;
    if (dv.nak_in > 0) { dv.nak_in--; return R_NAK; }
    if (dv.stall_in) return R_STALL;
    if (dv.err_in > 0) { dv.err_in--; return R_ERR; }
    if (dv.qi >= dv.qn) return R_NAK;                           /* nothing to say */
    if (hc_dt != dv.in_tog) { dv.toggle_errors++; return R_ERR; }
    fpkt_t *k = &dv.q[dv.qi++];
    memcpy(pkt, k->p, k->n); *n = k->n; dv.in_tog ^= 1;
    return R_ACK;
}

static int dev_out(u8 ep, int setup, u32 hc_dt, const u8 *pkt, u32 n) {
    if (ep == 0) {
        if (setup) {
            if (hc_dt != 0) dv.toggle_errors++;
            memcpy(dv.setup, pkt, 8); dv.n_setups++;
            u32 wl = (u32)dv.setup[6] | ((u32)dv.setup[7] << 8);
            if ((dv.setup[0] & 0x80) && wl) { dv.ctl_total = wl < dv.ctl_resp_len ? wl : dv.ctl_resp_len; dv.ctl_off = 0; dv.ctl_tog = 1; dv.ctl_stage = 1; }
            else dv.ctl_stage = 2;
            return R_ACK;
        }
        if (dv.ctl_stage == 3) {                                /* the status stage after data: a zero-length OUT, DATA1 */
            if (hc_dt != 1) { dv.toggle_errors++; return R_ERR; }
            dv.ctl_stage = 0; return R_ACK;
        }
        return R_NAK;
    }
    if (ep != 2) return R_NAK;
    if (dv.nak_out > 0) { dv.nak_out--; return R_NAK; }
    if (dv.stall_out) return R_STALL;
    if (dv.err_out > 0) { dv.err_out--; return R_ERR; }
    if (hc_dt != dv.out_expect) { dv.toggle_errors++; return R_ACK; }     /* a real device ACKs a repeated packet and throws its data away */
    if (dv.out_len + n <= sizeof dv.out) memcpy(dv.out + dv.out_len, pkt, n);
    dv.out_len += n; dv.out_pkts++; if (n == 0) dv.out_zlps++;
    dv.out_expect ^= 1;
    return R_ACK;
}

/* ================= the fake controller ================= */
static int hc_faults;                                          /* the controller was asked to touch a buffer page that is not there */

static void hc_move(u32 qh, u32 *cpage, u32 *off, u8 *buf, u32 n, int write) {
    for (u32 i = 0; i < n; i++) {
        if (*cpage > 4) { hc_faults++; return; }
        u8 *m = (u8 *)(uintptr_t)((RD(qh + 28 + 4 * *cpage) & ~0xFFFu) + *off);
        if (write) *m = buf[i]; else buf[i] = *m;
        if (++*off == 0x1000) { *off = 0; (*cpage)++; }
    }
}

static void qh_visit(u32 qh) {
    u32 tok = RD(qh + 24);
    if (!(tok & 0x80u) && !(tok & 0x40u)) {                     /* an idle overlay: fetch the next qTD */
        u32 nq = RD(qh + 16);
        if (nq & 1u) return;
        u32 q = nq & ~0x1Fu;
        RD(qh + 12) = q; RD(qh + 16) = RD(q); RD(qh + 20) = RD(q + 4); RD(qh + 24) = RD(q + 8);
        for (u32 k = 0; k < 5; k++) RD(qh + 28 + 4 * k) = RD(q + 12 + 4 * k);
        if (!((RD(qh + 4) >> 14) & 1u)) hc_faults++;             /* this driver always supplies the toggle itself (DTC = 1) */
        tok = RD(qh + 24);
    }
    if (!(tok & 0x80u) || (tok & 0x40u)) return;                 /* nothing active, or halted */

    u32 ch = RD(qh + 4), addr = ch & 0x7Fu, ep = (ch >> 8) & 15u, mps = (ch >> 16) & 0x7FFu;
    u32 pid = (tok >> 8) & 3u, total = (tok >> 16) & 0x7FFFu, dt = tok >> 31, cerr = (tok >> 10) & 3u, cpage = (tok >> 12) & 7u;
    u32 off = RD(qh + 28) & 0xFFFu, cur = RD(qh + 12);
    u8 pkt[1024]; u32 n = 0; int r;
    if (addr != dv.addr) r = R_ERR;                              /* nobody answers */
    else if (pid == 1) r = dev_in((u8)ep, mps, dt, pkt, &n);
    else {
        n = total < mps ? total : mps;
        u32 c2 = cpage, o2 = off;
        hc_move(qh, &c2, &o2, pkt, n, 0);
        r = dev_out((u8)ep, pid == 2, dt, pkt, n);
    }
    if (r == R_NAK) return;
    if (r == R_STALL) tok = (tok & ~0x80u) | 0x40u;
    else if (r == R_ERR) {
        if (cerr > 1) { tok = (tok & ~(3u << 10)) | ((cerr - 1) << 10); RD(qh + 24) = tok; return; }     /* try again */
        tok = (tok & ~0x80u & ~(3u << 10)) | 0x40u | 0x08u;                                              /* out of tries: halted, transaction error */
    } else {
        int done, shortp = 0;
        if (pid == 1) {
            if (n > total) { tok = (tok & ~0x80u) | 0x40u | 0x10u; goto writeback; }                     /* babble */
            hc_move(qh, &cpage, &off, pkt, n, 1);
            total -= n;
            shortp = (n < mps && total > 0);
            done = (total == 0 || n < mps);
        } else {
            hc_move(qh, &cpage, &off, pkt, n, 0);                 /* advance the pointers over what was sent */
            total -= n; done = (total == 0);
        }
        dt ^= 1u;
        tok = (tok & 0x0000837Fu) | (3u << 10) | (cpage << 12) | (total << 16) | (dt << 31) | (done ? 0u : 0x80u);   /* keep PID, IOC and the status bits; the rest is rewritten */
        RD(qh + 28) = (RD(qh + 28) & ~0xFFFu) | off;
        if (done && shortp) RD(qh + 16) = RD(qh + 20);            /* a short packet: carry on at the ALTERNATE next qTD */
    }
writeback:
    RD(qh + 24) = tok;
    if (!(tok & 0x80u)) RD(cur + 8) = tok;                       /* a retired qTD gets its token written back */
}

static void walk_ring(void) {
    u32 op = A(mmio) + 0x10, start = RD(op + 0x18) & ~0x1Fu, q = start;
    if (!start) return;
    for (int n = 0; n < 8; n++) {
        qh_visit(q);
        u32 link = RD(q);
        if (link & 1u) break;
        q = link & ~0x1Fu;
        if (q == start) break;
    }
}

static void hc_tick(void) {
    u32 op = A(mmio) + 0x10;
    if (!RD(A(mmio))) return;                                    /* not set up yet (the capability length is zero) */
    u32 cmd = RD(op), sts = RD(op + 4);
    if (cmd & 2u) { cmd &= ~2u; RD(op) = cmd; }                  /* the reset finishes at once */
    int run = cmd & 1u;
    sts &= ~((1u << 12) | (1u << 14) | (1u << 15));
    if (!run) sts |= 1u << 12;
    if (run && (cmd & (1u << 4))) sts |= 1u << 14;
    if (run && (cmd & (1u << 5))) sts |= 1u << 15;
    RD(op + 4) = sts;
    if (run && (cmd & (1u << 5))) for (int p = 0; p < 8; p++) walk_ring();
}

/* ================= the scenarios ================= */
static usb_hc_t *hc;
static usb_dev_t d;
static u32 async_on(void) { return RD(A(mmio) + 0x10) & (1u << 5); }

/* a transfer in the arena: fill it with the guard byte, run, and check nothing outside [buf, buf+len) changed */
#define GUARD 0xA5
static u8 *abuf(u32 off) { return arena + off; }
static void arena_fill(void) { memset(arena, GUARD, sizeof arena); }
static int guards_ok(u32 off, u32 len) {
    for (u32 i = 0; i < off; i++) if (arena[i] != GUARD) return 0;
    for (u32 i = off + len; i < sizeof arena; i++) if (arena[i] != GUARD) return 0;
    return 1;
}

static void new_dev(void) {
    dev_reset();
    memset(&d, 0, sizeof d);
    d.present = 1; d.hc = 0; d.speed = USB_SPEED_HIGH; d.addr = 1; d.mps0 = 64; d.bin = 1; d.bout = 2; d.bmps = 512;
    ehci_setup_bulk(hc, &d);
}

static void test_packets(void) {
    printf("ehci_bulk_packets\n");
    CHECK(ehci_bulk_packets(31, 31, 512, 0) == 1, "OUT 31");
    CHECK(ehci_bulk_packets(4096, 4096, 512, 0) == 8, "OUT 4096");
    CHECK(ehci_bulk_packets(512, 512, 512, 0) == 1, "OUT 512");
    CHECK(ehci_bulk_packets(513, 513, 512, 0) == 2, "OUT 513");
    CHECK(ehci_bulk_packets(0, 0, 512, 0) == 1, "OUT zero-length");
    CHECK(ehci_bulk_packets(0, 0, 512, 1) == 1, "IN zero-length");
    CHECK(ehci_bulk_packets(13, 13, 512, 1) == 1, "IN 13");
    CHECK(ehci_bulk_packets(4096, 4096, 512, 1) == 8, "IN 4096 whole");
    CHECK(ehci_bulk_packets(100, 4096, 512, 1) == 1, "IN short 100 of 4096");
    CHECK(ehci_bulk_packets(1024, 4096, 512, 1) == 3, "IN 1024 of 4096: two full packets and the zero-length one that ended it");
    CHECK(ehci_bulk_packets(0, 13, 512, 1) == 1, "IN zero-length packet when 13 were wanted");
    CHECK(ehci_bulk_packets(512, 512, 512, 1) == 1, "IN 512 of 512: no extra packet");
    CHECK(ehci_bulk_packets(1000, 4096, 512, 1) == 2, "IN 1000 of 4096: one full and one short");
    CHECK(ehci_bulk_packets(5, 5, 0, 1) == 0, "mps 0");
}

static void test_init_and_ring(void) {
    printf("init and the asynchronous ring\n");
    memset(mmio, 0, sizeof mmio); memset(dma, 0, sizeof dma);
    mmio[0] = 0x10; mmio[4] = 2;                                 /* CAPLENGTH 16, two ports, no capabilities */
    hc = &usb_hcs[0]; memset(hc, 0, sizeof *hc);
    hc->type = USB_HC_EHCI; hc->idx = 0; hc->dma = A(dma);
    pci_device_t pd; memset(&pd, 0, sizeof pd); pd.bar0 = A(mmio);
    int ok = ehci_init(hc, &pd);
    CHECK(ok == 1, "ehci_init returned %d", ok);
    u32 ctl = hc->dma + EHCI_QH_CTL, bulk = hc->dma + EHCI_QH_BULK, op = A(mmio) + 0x10;
    CHECK(RD(ctl) == (bulk | 2u), "the control QH links to the bulk QH (%08x)", RD(ctl));
    CHECK(RD(bulk) == (ctl | 2u), "the bulk QH links back to the control QH (%08x)", RD(bulk));
    CHECK(RD(ctl + 4) & (1u << 15), "the control QH is the head of the reclamation list");
    CHECK(!(RD(bulk + 4) & (1u << 15)), "the bulk QH is not");
    CHECK(RD(op + 0x18) == ctl, "ASYNCLISTADDR is the control QH");
    CHECK(!async_on(), "the asynchronous schedule is off after init");
    CHECK((RD(bulk + 16) & 1u) && (RD(bulk + 20) & 1u), "the bulk QH starts idle: no next qTD");
    CHECK(((RD(bulk + 4) >> 12) & 3u) == 2u && ((RD(bulk + 4) >> 14) & 1u), "high speed, qTD-supplied toggle");
}

static void test_control(void) {
    printf("control transfers through the two-QH ring\n");
    new_dev();
    for (int i = 0; i < 18; i++) dv.ctl_resp[i] = (u8)(0x40 + i);
    dv.ctl_resp_len = 18;
    u8 s[8]; usb_setup_pkt(s, 0x80, 6, 0x0100, 0, 18);
    memset(usb_cbuf, 0, sizeof usb_cbuf);
    int r = ehci_control(hc, &d, s, 18, 1);
    CHECK(r == 18, "GET_DESCRIPTOR returned %d", r);
    CHECK(memcmp(usb_cbuf, dv.ctl_resp, 18) == 0, "the 18 descriptor bytes arrived");
    CHECK(dv.n_setups == 1 && memcmp(dv.setup, s, 8) == 0, "the device saw the SETUP packet");
    usb_setup_pkt(s, 0x00, 9, 1, 0, 0);
    r = ehci_control(hc, &d, s, 0, 0);
    CHECK(r == 0, "SET_CONFIGURATION (no data stage) returned %d", r);
    /* a data stage longer than one packet: 100 bytes in 64-byte packets, the second one short */
    for (int i = 0; i < 100; i++) dv.ctl_resp[i] = (u8)(i * 3 + 1);
    dv.ctl_resp_len = 100;
    usb_setup_pkt(s, 0x80, 6, 0x0200, 0, 100);
    r = ehci_control(hc, &d, s, 100, 1);
    CHECK(r == 100 && memcmp(usb_cbuf, dv.ctl_resp, 100) == 0, "100 bytes over two packets (%d)", r);
    CHECK(dv.toggle_errors == 0, "no toggle errors in the control transfers (%d)", dv.toggle_errors);
    CHECK(!async_on(), "a control transfer leaves the schedule stopped");
}

static void test_setup_bulk(void) {
    printf("ehci_setup_bulk\n");
    usb_dev_t t; memset(&t, 0, sizeof t);
    t.bin = 1; t.bout = 2; t.bmps = 512; t.dt_in = 1; t.dt_out = 1;
    CHECK(ehci_setup_bulk(hc, &t) == 1 && t.dt_in == 0 && t.dt_out == 0, "good endpoints are accepted and the toggles start at 0");
    t.bmps = 0;   CHECK(ehci_setup_bulk(hc, &t) == 0, "no packet size is refused");
    t.bmps = 1024; CHECK(ehci_setup_bulk(hc, &t) == 0, "a packet size above 512 is refused");
    t.bmps = 512; t.bin = 0; CHECK(ehci_setup_bulk(hc, &t) == 0, "endpoint 0 as a bulk endpoint is refused");
    t.bin = 1; t.bout = 16; CHECK(ehci_setup_bulk(hc, &t) == 0, "endpoint 16 is refused");
}

static void test_out(void) {
    printf("bulk OUT\n");
    new_dev(); arena_fill();
    u8 *b = abuf(0x1000);                                         /* page-aligned, like usb_cbw */
    memcpy(b, pat, 31);
    int r = ehci_bulk(hc, &d, 0, b, 31);
    CHECK(r == 31, "OUT 31 returned %d", r);
    CHECK(dv.out_len == 31 && memcmp(dv.out, pat, 31) == 0, "the device got the 31 bytes");
    CHECK(d.dt_out == 1 && d.dt_in == 0, "one packet: the OUT toggle flipped (%d), the IN one did not (%d)", d.dt_out, d.dt_in);
    CHECK(async_on(), "the asynchronous schedule is left running after a bulk transfer");
    r = ehci_bulk(hc, &d, 0, b, 31);
    CHECK(r == 31 && d.dt_out == 0, "a second 31 bytes: toggle back to 0 (%d)", d.dt_out);
    /* four sectors at once: eight 512-byte packets, an even number: the toggle ends where it began */
    memcpy(b, pat + 100, 4096);
    r = ehci_bulk(hc, &d, 0, b, 4096);
    CHECK(r == 4096 && d.dt_out == 0, "OUT 4096: %d bytes, toggle %d", r, d.dt_out);
    CHECK(memcmp(dv.out + 62, pat + 100, 4096) == 0, "the 4096 bytes arrived in order");
    memcpy(b, pat, 512);
    r = ehci_bulk(hc, &d, 0, b, 512);
    CHECK(r == 512 && d.dt_out == 1, "OUT 512: one packet, toggle %d", d.dt_out);
    r = ehci_bulk(hc, &d, 0, b, 0);
    CHECK(r == 0 && d.dt_out == 0 && dv.out_zlps == 1, "OUT zero-length: a zero-length packet went out and the toggle flipped (zlps %d, toggle %d)", dv.out_zlps, d.dt_out);
    CHECK(dv.toggle_errors == 0, "no toggle errors (%d)", dv.toggle_errors);
}

static void test_in(void) {
    printf("bulk IN\n");
    new_dev(); arena_fill();
    u8 *b = abuf(0x2000);
    dev_say(pat, 4096, 512, 0);
    int r = ehci_bulk(hc, &d, 1, b, 4096);
    CHECK(r == 4096 && memcmp(b, pat, 4096) == 0, "IN 4096 (%d)", r);
    CHECK(d.dt_in == 0, "eight packets: the toggle is where it began (%d)", d.dt_in);
    CHECK(guards_ok(0x2000, 4096), "nothing outside the buffer was touched");
    dev_say(pat + 5000, 512, 512, 0);
    r = ehci_bulk(hc, &d, 1, b, 512);
    CHECK(r == 512 && d.dt_in == 1 && memcmp(b, pat + 5000, 512) == 0, "IN 512: toggle %d", d.dt_in);
    dev_say(pat + 9000, 13, 512, 0);                              /* a CSW */
    r = ehci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 13 && d.dt_in == 0 && memcmp(b, pat + 9000, 13) == 0, "IN 13: toggle %d", d.dt_in);
    /* the device has less to say than was asked for: a short packet ends the qTD */
    dev_say(pat + 200, 100, 512, 0);
    r = ehci_bulk(hc, &d, 1, b, 4096);
    CHECK(r == 100 && memcmp(b, pat + 200, 100) == 0, "IN short: 100 of 4096 (%d)", r);
    CHECK(d.dt_in == 1, "the short packet flipped the toggle (%d)", d.dt_in);
    /* ... and one that ends on a packet boundary, so the device needs a zero-length packet to say it is done */
    dev_say(pat + 3000, 1024, 512, 1);
    r = ehci_bulk(hc, &d, 1, b, 4096);
    CHECK(r == 1024 && memcmp(b, pat + 3000, 1024) == 0, "IN ended by a zero-length packet: 1024 of 4096 (%d)", r);
    CHECK(d.dt_in == 0, "two full packets and the empty one: three packets, the toggle flipped (%d)", d.dt_in);
    dev_say(pat, 13, 512, 0);                                     /* a following CSW proves both sides agree on the toggle */
    r = ehci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 13 && dv.toggle_errors == 0, "the next transfer is accepted: %d bytes, toggle errors %d", r, dv.toggle_errors);
    /* the device answers a zero-length packet where 13 bytes were wanted */
    dev_say(pat, 0, 512, 0);
    r = ehci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 0, "IN zero-length packet: %d", r);
    dev_say(pat, 0, 512, 0);
    r = ehci_bulk(hc, &d, 1, b, 0);
    CHECK(r == 0 && dv.toggle_errors == 0, "IN with no data wanted gets the zero-length packet: %d", r);
    CHECK(dv.toggle_errors == 0, "no toggle errors (%d)", dv.toggle_errors);
}

static void test_pages(void) {
    printf("buffers that cross pages\n");
    new_dev(); arena_fill();
    /* IN into a buffer that starts in the middle of a page and crosses one boundary */
    u8 *b = abuf(0x1C00);
    dev_say(pat + 17, 2048, 512, 0);
    int r = ehci_bulk(hc, &d, 1, b, 2048);
    CHECK(r == 2048 && memcmp(b, pat + 17, 2048) == 0, "IN 2048 across a page boundary (%d)", r);
    CHECK(guards_ok(0x1C00, 2048), "no byte outside the buffer changed");
    /* OUT from the same place */
    memcpy(b, pat + 40, 2048);
    r = ehci_bulk(hc, &d, 0, b, 2048);
    CHECK(r == 2048 && memcmp(dv.out, pat + 40, 2048) == 0, "OUT 2048 across a page boundary (%d)", r);
    /* the worst case: 16384 bytes starting at the last byte of a page touch five pages */
    arena_fill();
    b = abuf(0x2FFF);
    dev_say(pat + 1, 16384, 512, 0);
    r = ehci_bulk(hc, &d, 1, b, 16384);
    CHECK(r == 16384 && memcmp(b, pat + 1, 16384) == 0, "IN 16384 from offset 0xFFF: five pages (%d)", r);
    CHECK(guards_ok(0x2FFF, 16384), "no byte outside it changed");
    memcpy(b, pat + 77, 16384);
    dv.out_len = 0;
    r = ehci_bulk(hc, &d, 0, b, 16384);
    CHECK(r == 16384 && dv.out_len == 16384 && memcmp(dv.out, pat + 77, 16384) == 0, "OUT 16384 from offset 0xFFF (%d)", r);
    r = ehci_bulk(hc, &d, 1, b, 16385);
    CHECK(r == -1, "more than 16384 bytes is refused (%d)", r);
    CHECK(dv.toggle_errors == 0 && hc_faults == 0, "no toggle errors (%d), no stray page accesses (%d)", dv.toggle_errors, hc_faults);
}

static void test_waits_and_errors(void) {
    printf("NAK, STALL, errors, babble and timeouts\n");
    new_dev(); arena_fill();
    u8 *b = abuf(0x1000);
    /* the device is busy for a while */
    dv.nak_in = 40; dev_say(pat, 512, 512, 0);
    int r = ehci_bulk(hc, &d, 1, b, 512);
    CHECK(r == 512 && memcmp(b, pat, 512) == 0, "40 NAKs, then the data (%d)", r);
    dv.nak_out = 25; memcpy(b, pat, 31);
    r = ehci_bulk(hc, &d, 0, b, 31);
    CHECK(r == 31, "25 NAKs on OUT, then it goes through (%d)", r);
    /* a stall */
    dv.stall_in = 1; dev_say(pat, 13, 512, 0);
    r = ehci_bulk(hc, &d, 1, b, 13);
    CHECK(r == -2, "STALL is -2 (%d)", r);
    CHECK(!async_on(), "after a stall the schedule is stopped and the QH idle");
    CHECK((RD(hc->dma + EHCI_QH_BULK + 16) & 1u), "the bulk QH has no next qTD");
    ehci_clear_halt(hc, &d, 1);
    CHECK(d.dt_in == 0, "clearing the halt puts the IN toggle back to 0");
    dv.stall_in = 0; dv.in_tog = 0;                               /* what CLEAR_FEATURE(ENDPOINT_HALT) does in the device */
    r = ehci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 13 && dv.toggle_errors == 0, "the endpoint works again (%d, toggle errors %d)", r, dv.toggle_errors);
    dv.stall_out = 1; r = ehci_bulk(hc, &d, 0, b, 31);
    CHECK(r == -2, "STALL on OUT is -2 too (%d)", r);
    dv.stall_out = 0; ehci_clear_halt(hc, &d, 0); dv.out_expect = 0;
    r = ehci_bulk(hc, &d, 0, b, 31);
    CHECK(r == 31, "OUT works again after the halt is cleared (%d)", r);
    /* a transaction error: two bad tries are survived (CERR is 3), three are not */
    dv.err_in = 2; dev_say(pat, 13, 512, 0);
    r = ehci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 13, "two transaction errors are retried (%d)", r);
    dv.err_in = 3; dev_say(pat, 13, 512, 0);
    r = ehci_bulk(hc, &d, 1, b, 13);
    CHECK(r == -1, "three in a row make the transfer fail with -1 (%d)", r);
    CHECK(!async_on(), "and the schedule is stopped");
    ehci_clear_halt(hc, &d, 1); dv.err_in = 0; dv.qi = dv.qn;
    /* babble: the device sends 512 bytes where 100 were asked for */
    dev_say(pat, 512, 512, 0);
    r = ehci_bulk(hc, &d, 1, b, 100);
    CHECK(r == -1, "a device that sends more than was asked for is an error (%d)", r);
    ehci_clear_halt(hc, &d, 1); dv.in_tog = 0; dv.qi = dv.qn;           /* (the babbling packet did count in the device) */
    /* a device that never answers: the wait runs out, and nothing is left running */
    u32 t0 = delay_total;
    dv.never_in = 1;
    r = ehci_bulk(hc, &d, 1, b, 13);
    CHECK(r == -1, "a timeout is -1 (%d)", r);
    CHECK(delay_total - t0 >= 3900 && delay_total - t0 < 4200, "after about 4 seconds (%u ms)", delay_total - t0);
    CHECK(!async_on() && (RD(hc->dma + EHCI_QH_BULK + 16) & 1u) && !(RD(hc->dma + EHCI_QH_BULK + 24) & 0x80u), "the schedule is stopped and the QH idle");
    dv.never_in = 0; ehci_clear_halt(hc, &d, 1);
    dv.qi = dv.qn;
    dev_say(pat + 31, 13, 512, 0);
    r = ehci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 13 && memcmp(b, pat + 31, 13) == 0, "and the next transfer starts the schedule again (%d)", r);
    CHECK(dv.toggle_errors == 0, "no toggle errors (%d)", dv.toggle_errors);
    CHECK(hc_faults == 0, "no stray page accesses (%d)", hc_faults);
}

static void test_mixed(void) {
    printf("control and bulk transfers interleaved\n");
    new_dev(); arena_fill();
    u8 *b = abuf(0x1000);
    u8 s[8];
    for (int round = 0; round < 6; round++) {
        memcpy(b, pat + round, 31);
        int r = ehci_bulk(hc, &d, 0, b, 31);
        CHECK(r == 31, "round %d: CBW out (%d)", round, r);
        dev_say(pat + 1000 * round, 4096, 512, 0);
        r = ehci_bulk(hc, &d, 1, b, 4096);
        CHECK(r == 4096 && memcmp(b, pat + 1000 * round, 4096) == 0, "round %d: data in (%d)", round, r);
        dev_say(pat + 7, 13, 512, 0);
        r = ehci_bulk(hc, &d, 1, b, 13);
        CHECK(r == 13, "round %d: CSW in (%d)", round, r);
        if (round % 2) {                                          /* a control request (CLEAR_FEATURE-like, no data) in between */
            usb_setup_pkt(s, 0x02, 1, 0, 0x81, 0);
            r = ehci_control(hc, &d, s, 0, 0);
            CHECK(r == 0, "round %d: control request (%d)", round, r);
        }
    }
    CHECK(dv.toggle_errors == 0, "no toggle errors over six commands (%d)", dv.toggle_errors);
}

int main(void) {
    for (u32 i = 0; i < sizeof pat; i++) pat[i] = (u8)((i * 7u + (i >> 8) * 13u + 3u) & 0xFFu);
    test_packets();
    test_init_and_ring();
    test_control();
    test_setup_bulk();
    test_out();
    test_in();
    test_pages();
    test_waits_and_errors();
    test_mixed();
    printf("host_ehci_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
