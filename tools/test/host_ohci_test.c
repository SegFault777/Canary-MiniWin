/* SPDX-License-Identifier: GPL-3.0-only */
/* host_ohci_test.c -- the OHCI driver (src/drivers/bus/usb/ohci.c) against a FAKE OHCI controller and the fake USB device of host_usb_fakedev.h.
 *
 * The fake controller is the hardware. It keeps the operational registers in memory, and every delay_ms() the driver makes is one frame (1 ms) for it:
 * it walks the control list (when ControlListEnable and ControlListFilled are set) and the bulk list (BulkListEnable and BulkListFilled) from their
 * head EDs, passes over every ED that has its skip bit or its halted bit set or whose HeadP has reached TailP, and runs up to 20 transactions per ED
 * per frame. A transaction follows the specification: the data toggle is the TD's own when the TD says so (bit 25) and the ED's carry bit otherwise,
 * the buffer runs from CurrentBufferPointer to BufferEnd and, where the two are on different pages, continues on BufferEnd's page (so a TD that spans more
 * than two pages is caught as a fault), an IN packet shorter than the maximum packet ends the TD (without an error only when buffer rounding is on, else
 * it is a data underrun), a NAK is retried next frame, a transaction error is tried three times before the TD retires with a condition code and the ED is
 * halted, a retired TD is linked into the done queue in the HCCA and the ED's HeadP moves on to the TD's NextTD.
 *
 * The fake device ENFORCES the data toggle (every scenario ends by asserting that no wrong toggle was seen): QEMU's OHCI model never looks at it.
 * tools/test/run_host_ohci.sh builds it -m32 (the driver treats a pointer as a 32-bit bus address) with ASan/UBSan and runs it. */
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
static u32 reset_ms;                                          /* milliseconds spent in the USBRESET state */
static void note_delay(u32 ms);
void delay_ms(u32 ms) { delay_total += ms; note_delay(ms); hc_tick(); }       /* a millisecond is one frame: the controller gets that long to work */
void pci_enable_bus_mastering(u8 b, u8 s, u8 f) { (void)b; (void)s; (void)f; }

#include "../../src/drivers/bus/usb/usb.c"                    /* usb_hcs[], usb_devs[], usb_cbuf, usb_mbuf, usb_bulk_packets() */
#include "../../src/drivers/bus/usb/ohci.c"
#include "host_usb_fakedev.h"

#define RD(a)  (*(volatile u32 *)(uintptr_t)(a))
#define A(p)   ((u32)(uintptr_t)(p))

static u8 mmio[0x100] __attribute__((aligned(4096)));         /* the operational registers */
static u8 dma[0x10000] __attribute__((aligned(4096)));        /* the controller's 64 KB slice */
static u8 arena[0x10000] __attribute__((aligned(4096)));      /* data buffers live here, with guard bytes around them */
static u8 pat[0x10000];                                        /* a recognisable byte pattern */

static int checks, fails;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("  FAIL  line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ================= the fake controller ================= */
static int hc_faults;                                          /* a TD the controller could not legally run, or a buffer page that is not there */

/* where byte `a` of a TD lives: on CurrentBufferPointer's page as it is, on any later page on BufferEnd's page */
static u32 td_phys(u32 cbp, u32 be, u32 a) { return ((a >> 12) == (cbp >> 12)) ? a : ((be & ~0xFFFu) | (a & 0xFFFu)); }

enum { C_OK = 0, C_STALL = 4, C_NORESP = 5, C_OVERRUN = 8, C_UNDERRUN = 9 };

static void td_retire(u32 ed, u32 td, u32 t0, u32 cbp, u32 next, u32 carry, u32 cc) {
    u32 hcca = RD(A(mmio) + 0x18);
    RD(td) = (t0 & 0x0FFFFFFFu) | (cc << 28);
    RD(td + 4) = cbp;
    RD(td + 8) = RD(hcca + 0x84);                                /* the done queue: this TD in front of whatever is there */
    RD(hcca + 0x84) = td;
    RD(ed + 8) = (next & ~0xFu) | (carry << 1) | (cc ? 1u : 0u);  /* HeadP moves on; the ED is halted when the TD failed */
}

/* one transaction of the TD at the head of `ed`. Returns 1 when something happened (an ACK, a retry, a retirement), 0 on a NAK. */
static int td_step(u32 ed, u32 ch) {
    u32 hp = RD(ed + 8), td = hp & ~0xFu;
    u32 t0 = RD(td), cbp = RD(td + 4), next = RD(td + 8), be = RD(td + 12);
    u32 round = (t0 >> 18) & 1u, dp = (t0 >> 19) & 3u, T = (t0 >> 24) & 3u, ec = (t0 >> 26) & 3u;
    u32 fa = ch & 0x7Fu, ep = (ch >> 7) & 15u, mps = (ch >> 16) & 0x7FFu;
    u32 carry = (hp >> 1) & 1u, tog = (T & 2u) ? (T & 1u) : carry;
    u32 remaining = cbp ? be + 1u - cbp : 0;
    if (cbp && (((be >> 12) - (cbp >> 12)) > 1u || be < cbp)) hc_faults++;      /* a buffer that spans more than two pages is not a legal TD */
    u8 pkt[1024]; u32 n = 0; int r;
    if (fa != dv.addr) r = R_ERR;                                /* nobody answers */
    else if (dp == 2u) r = dev_in((u8)ep, mps, tog, pkt, &n);
    else {
        n = remaining < mps ? remaining : mps;
        for (u32 i = 0; i < n; i++) pkt[i] = *(u8 *)(uintptr_t)td_phys(cbp, be, cbp + i);
        r = dev_out((u8)ep, dp == 0u, tog, pkt, n);
    }
    if (r == R_NAK) return 0;
    if (r == R_STALL) { td_retire(ed, td, t0, cbp, next, carry, C_STALL); return 1; }
    if (r == R_ERR) {
        if (ec < 2u) { RD(td) = (t0 & ~(3u << 26)) | ((ec + 1u) << 26); return 1; }      /* three tries */
        td_retire(ed, td, t0, cbp, next, carry, C_NORESP); return 1;
    }
    /* ACK */
    if (dp == 2u) {
        if (n > remaining) { td_retire(ed, td, t0, cbp, next, carry, C_OVERRUN); return 1; }
        for (u32 i = 0; i < n; i++) *(u8 *)(uintptr_t)td_phys(cbp, be, cbp + i) = pkt[i];
    }
    u32 left = remaining - n;
    carry = tog ^ 1u;
    if (T & 2u) t0 ^= (1u << 24);                                /* the TD's own toggle moves on too */
    cbp = left ? cbp + n : 0;
    int shortp = (dp == 2u && n < mps && left > 0);
    if (left == 0) { td_retire(ed, td, t0, cbp, next, carry, C_OK); return 1; }
    if (shortp) { td_retire(ed, td, t0, cbp, next, carry, round ? C_OK : C_UNDERRUN); return 1; }
    RD(td) = t0; RD(td + 4) = cbp;                               /* more to do in this TD */
    RD(ed + 8) = (hp & ~2u) | (carry << 1);
    return 1;
}

/* a pass over one list. Returns 1 if any ED had work. */
static int run_list(u32 head) {
    int work = 0;
    for (u32 ed = head & ~0xFu, guard = 0; ed && guard < 8; ed = RD(ed + 12) & ~0xFu, guard++) {
        u32 ch = RD(ed), hp = RD(ed + 8), tail = RD(ed + 4) & ~0xFu;
        if ((ch & (1u << 14)) || (hp & 1u) || (hp & ~0xFu) == tail) continue;       /* skipped, halted or empty */
        work = 1;
        for (int n = 0; n < 20; n++) {
            hp = RD(ed + 8);
            if ((hp & 1u) || (hp & ~0xFu) == tail) break;
            if (!td_step(ed, ch)) break;                         /* NAK: next frame */
        }
    }
    return work;
}

static void note_delay(u32 ms) { if (RD(A(mmio)) && ((RD(A(mmio) + 4) >> 6) & 3u) == 0) reset_ms += ms; }

static void hc_tick(void) {
    u32 m = A(mmio);
    if (!RD(m)) return;                                          /* not set up yet (the revision register reads zero) */
    u32 cs = RD(m + 8);
    if (cs & 1u) { cs &= ~1u; RD(m + 8) = cs; }                  /* HostControllerReset finishes at once */
    u32 ctrl = RD(m + 4);
    if (((ctrl >> 6) & 3u) != 2u) return;                        /* not operational */
    if ((ctrl & (1u << 4)) && (cs & (1u << 1))) { if (!run_list(RD(m + 0x20))) RD(m + 8) = RD(m + 8) & ~(1u << 1); }
    if ((ctrl & (1u << 5)) && (cs & (1u << 2))) { if (!run_list(RD(m + 0x28))) RD(m + 8) = RD(m + 8) & ~(1u << 2); }
}

/* ================= the scenarios ================= */
static usb_hc_t *hc;
static usb_dev_t d;

#define GUARD 0xA5
static u8 *abuf(u32 off) { return arena + off; }
static void arena_fill(void) { memset(arena, GUARD, sizeof arena); }
static int guards_ok(u32 off, u32 len) {
    for (u32 i = 0; i < off; i++) if (arena[i] != GUARD) return 0;
    for (u32 i = off + len; i < sizeof arena; i++) if (arena[i] != GUARD) return 0;
    return 1;
}
static u32 bulk_ed(void) { return hc->dma + OHCI_BED; }
static int bulk_idle(void) {                                    /* skipped, empty, not halted */
    u32 ed = bulk_ed();
    return (RD(ed) & (1u << 14)) && (RD(ed + 8) & ~0xFu) == (RD(ed + 4) & ~0xFu) && !(RD(ed + 8) & 1u);
}

static u32 PK;                                                  /* the packet size of the fake device's bulk endpoints in this scenario */
static void new_dev(u32 mps) {
    dev_reset();
    memset(&d, 0, sizeof d);
    d.present = 1; d.hc = 0; d.speed = USB_SPEED_FULL; d.addr = 1; d.mps0 = 8; d.bin = 1; d.bout = 2; d.bmps = (u16)mps;
    PK = mps;
    ohci_setup_bulk(hc, &d);
}

static void test_init(void) {
    printf("init\n");
    memset(mmio, 0, sizeof mmio); memset(dma, 0, sizeof dma);
    RD(A(mmio)) = 0x10;                                          /* HcRevision: OHCI 1.0 */
    RD(A(mmio) + 0x48) = 2;                                      /* HcRhDescriptorA: two ports */
    hc = &usb_hcs[0]; memset(hc, 0, sizeof *hc);
    hc->type = USB_HC_OHCI; hc->idx = 0; hc->dma = A(dma);
    pci_device_t pd; memset(&pd, 0, sizeof pd); pd.bar0 = A(mmio);
    int ok = ohci_init(hc, &pd);
    CHECK(ok == 1, "ohci_init returned %d", ok);
    u32 m = A(mmio);
    CHECK(((RD(m + 4) >> 6) & 3u) == 2u, "operational");
    CHECK(reset_ms >= 50, "the bus was reset (USBRESET state) for at least 50 ms before the controller went operational (%u ms)", reset_ms);
    CHECK(hc->nports == 2, "two ports (%d)", hc->nports);
    CHECK(!(RD(m + 4) & (1u << 5)), "the bulk list is off until a drive is set up");
}

static void test_setup_bulk(void) {
    printf("ohci_setup_bulk\n");
    usb_dev_t t; memset(&t, 0, sizeof t);
    t.bin = 1; t.bout = 2; t.bmps = 64; t.dt_in = 1; t.dt_out = 1;
    CHECK(ohci_setup_bulk(hc, &t) == 1 && t.dt_in == 0 && t.dt_out == 0, "good endpoints are accepted and the toggles start at 0");
    u32 m = A(mmio);
    CHECK(RD(m + 0x28) == bulk_ed(), "HcBulkHeadED is the bulk ED (%08x)", RD(m + 0x28));
    CHECK(RD(m + 4) & (1u << 5), "BulkListEnable is on");
    CHECK(bulk_idle(), "the ED is skipped and empty");
    t.bmps = 0;   CHECK(ohci_setup_bulk(hc, &t) == 0, "no packet size is refused");
    t.bmps = 512; CHECK(ohci_setup_bulk(hc, &t) == 0, "a high-speed packet size is refused");
    t.bmps = 64; t.bin = 0; CHECK(ohci_setup_bulk(hc, &t) == 0, "endpoint 0 as a bulk endpoint is refused");
    t.bin = 1; t.bout = 16; CHECK(ohci_setup_bulk(hc, &t) == 0, "endpoint 16 is refused");
}

static void test_control(void) {
    printf("control transfers (the list that was already there)\n");
    new_dev(64);
    for (int i = 0; i < 18; i++) dv.ctl_resp[i] = (u8)(0x40 + i);
    dv.ctl_resp_len = 18;
    u8 s[8]; usb_setup_pkt(s, 0x80, 6, 0x0100, 0, 18);
    memset(usb_cbuf, 0, sizeof usb_cbuf);
    int r = ohci_control(hc, &d, s, 18, 1);
    CHECK(r == 18, "GET_DESCRIPTOR returned %d", r);
    CHECK(memcmp(usb_cbuf, dv.ctl_resp, 18) == 0, "the 18 descriptor bytes arrived (8-byte packets: three of them)");
    CHECK(dv.n_setups == 1 && memcmp(dv.setup, s, 8) == 0, "the device saw the SETUP packet");
    usb_setup_pkt(s, 0x00, 9, 1, 0, 0);
    r = ohci_control(hc, &d, s, 0, 0);
    CHECK(r == 0, "SET_CONFIGURATION (no data stage) returned %d", r);
    for (int i = 0; i < 100; i++) dv.ctl_resp[i] = (u8)(i * 3 + 1);
    dv.ctl_resp_len = 100;
    usb_setup_pkt(s, 0x80, 6, 0x0200, 0, 100);
    r = ohci_control(hc, &d, s, 100, 1);
    CHECK(r == 100 && memcmp(usb_cbuf, dv.ctl_resp, 100) == 0, "100 bytes over thirteen packets (%d)", r);
    CHECK(dv.toggle_errors == 0, "no toggle errors in the control transfers (%d)", dv.toggle_errors);
    CHECK(bulk_idle(), "the bulk ED was left alone");
}

static void test_out(void) {
    printf("bulk OUT\n");
    new_dev(64); arena_fill();
    u8 *b = abuf(0x1000);
    memcpy(b, pat, 31);
    int r = ohci_bulk(hc, &d, 0, b, 31);
    CHECK(r == 31, "OUT 31 returned %d", r);
    CHECK(dv.out_len == 31 && memcmp(dv.out, pat, 31) == 0, "the device got the 31 bytes");
    CHECK(d.dt_out == 1 && d.dt_in == 0, "one packet: the OUT toggle flipped (%d), the IN one did not (%d)", d.dt_out, d.dt_in);
    CHECK(bulk_idle(), "afterwards the ED is skipped and empty");
    r = ohci_bulk(hc, &d, 0, b, 31);
    CHECK(r == 31 && d.dt_out == 0, "a second 31 bytes: toggle back to 0 (%d)", d.dt_out);
    memcpy(b, pat + 100, 4096);
    r = ohci_bulk(hc, &d, 0, b, 4096);
    CHECK(r == 4096 && d.dt_out == 0, "OUT 4096 (64 packets): %d bytes, toggle %d", r, d.dt_out);
    CHECK(memcmp(dv.out + 62, pat + 100, 4096) == 0, "the 4096 bytes arrived in order");
    memcpy(b, pat, 512);
    r = ohci_bulk(hc, &d, 0, b, 512);
    CHECK(r == 512 && d.dt_out == 0 && dv.out_pkts == 2 + 64 + 8, "OUT 512 is eight packets: toggle %d, packets so far %d", d.dt_out, dv.out_pkts);
    r = ohci_bulk(hc, &d, 0, b, 64);
    CHECK(r == 64 && d.dt_out == 1, "OUT 64: one packet, toggle %d", d.dt_out);
    r = ohci_bulk(hc, &d, 0, b, 65);
    CHECK(r == 65 && d.dt_out == 1, "OUT 65: two packets (64 and 1), toggle %d", d.dt_out);
    r = ohci_bulk(hc, &d, 0, b, 0);
    CHECK(r == 0 && d.dt_out == 0 && dv.out_zlps == 1, "OUT zero-length: a zero-length packet went out and the toggle flipped (zlps %d, toggle %d)", dv.out_zlps, d.dt_out);
    CHECK(dv.toggle_errors == 0, "no toggle errors (%d)", dv.toggle_errors);
}

static void test_in(void) {
    printf("bulk IN\n");
    new_dev(64); arena_fill();
    u8 *b = abuf(0x2000);
    dev_say(pat, 4096, PK, 0);
    int r = ohci_bulk(hc, &d, 1, b, 4096);
    CHECK(r == 4096 && memcmp(b, pat, 4096) == 0, "IN 4096 (%d)", r);
    CHECK(d.dt_in == 0, "sixty-four packets: the toggle is where it began (%d)", d.dt_in);
    CHECK(guards_ok(0x2000, 4096), "nothing outside the buffer was touched");
    dev_say(pat + 5000, 64, PK, 0);
    r = ohci_bulk(hc, &d, 1, b, 64);
    CHECK(r == 64 && d.dt_in == 1 && memcmp(b, pat + 5000, 64) == 0, "IN 64: toggle %d", d.dt_in);
    dev_say(pat + 9000, 13, PK, 0);                               /* a CSW */
    r = ohci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 13 && d.dt_in == 0 && memcmp(b, pat + 9000, 13) == 0, "IN 13: toggle %d", d.dt_in);
    dev_say(pat + 200, 100, PK, 0);                               /* less than asked for: a short packet ends the TD (buffer rounding) */
    r = ohci_bulk(hc, &d, 1, b, 4096);
    CHECK(r == 100 && memcmp(b, pat + 200, 100) == 0, "IN short: 100 of 4096 (%d)", r);
    CHECK(d.dt_in == 0, "two packets (64 and 36): the toggle is unchanged (%d)", d.dt_in);
    dev_say(pat + 3000, 128, PK, 1);                              /* ended by a zero-length packet */
    r = ohci_bulk(hc, &d, 1, b, 4096);
    CHECK(r == 128 && memcmp(b, pat + 3000, 128) == 0, "IN ended by a zero-length packet: 128 of 4096 (%d)", r);
    CHECK(d.dt_in == 1, "two full packets and the empty one: three packets, the toggle flipped (%d)", d.dt_in);
    dev_say(pat, 13, PK, 0);
    r = ohci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 13 && dv.toggle_errors == 0, "the next transfer is accepted: %d bytes, toggle errors %d", r, dv.toggle_errors);
    dev_say(pat, 0, PK, 0);
    r = ohci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 0, "IN zero-length packet where 13 were wanted: %d", r);
    dev_say(pat, 0, PK, 0);
    r = ohci_bulk(hc, &d, 1, b, 0);
    CHECK(r == 0 && dv.toggle_errors == 0, "IN with no data wanted gets the zero-length packet: %d", r);
    CHECK(bulk_idle(), "afterwards the ED is skipped and empty");
    CHECK(dv.toggle_errors == 0, "no toggle errors (%d)", dv.toggle_errors);
}

static void test_pages(void) {
    printf("buffers that cross a page boundary\n");
    new_dev(64); arena_fill();
    u8 *b = abuf(0x1C00);
    dev_say(pat + 17, 2048, PK, 0);
    int r = ohci_bulk(hc, &d, 1, b, 2048);
    CHECK(r == 2048 && memcmp(b, pat + 17, 2048) == 0, "IN 2048 across a page boundary (%d)", r);
    CHECK(guards_ok(0x1C00, 2048), "no byte outside the buffer changed");
    memcpy(b, pat + 40, 2048);
    r = ohci_bulk(hc, &d, 0, b, 2048);
    CHECK(r == 2048 && memcmp(dv.out, pat + 40, 2048) == 0, "OUT 2048 across a page boundary (%d)", r);
    /* the worst case for a TD: 4096 bytes starting on the last byte of a page, which touch exactly two pages */
    arena_fill();
    b = abuf(0x2FFF);
    dev_say(pat + 1, 4096, PK, 0);
    r = ohci_bulk(hc, &d, 1, b, 4096);
    CHECK(r == 4096 && memcmp(b, pat + 1, 4096) == 0, "IN 4096 from offset 0xFFF: two pages (%d)", r);
    CHECK(guards_ok(0x2FFF, 4096), "no byte outside it changed");
    memcpy(b, pat + 77, 4096);
    dv.out_len = 0;
    r = ohci_bulk(hc, &d, 0, b, 4096);
    CHECK(r == 4096 && dv.out_len == 4096 && memcmp(dv.out, pat + 77, 4096) == 0, "OUT 4096 from offset 0xFFF (%d)", r);
    dev_say(pat, 4097, PK, 0);
    u32 w0 = delay_total, q0 = (u32)dv.qi;
    r = ohci_bulk(hc, &d, 1, b, 4097);
    CHECK(r == -1 && delay_total == w0 && (u32)dv.qi == q0, "more than 4096 bytes is refused at once, without asking the device (%d, waited %u ms)", r, delay_total - w0);
    CHECK(bulk_idle(), "and the ED was not touched");
    dv.qi = dv.qn;
    CHECK(dv.toggle_errors == 0 && hc_faults == 0, "no toggle errors (%d), no illegal TDs (%d)", dv.toggle_errors, hc_faults);
}

static void test_waits_and_errors(void) {
    printf("NAK, STALL, errors, babble and timeouts\n");
    new_dev(64); arena_fill();
    u8 *b = abuf(0x1000);
    dv.nak_in = 40; dev_say(pat, 64, PK, 0);
    int r = ohci_bulk(hc, &d, 1, b, 64);
    CHECK(r == 64 && memcmp(b, pat, 64) == 0, "40 NAKs, then the data (%d)", r);
    dv.nak_out = 25; memcpy(b, pat, 31);
    r = ohci_bulk(hc, &d, 0, b, 31);
    CHECK(r == 31, "25 NAKs on OUT, then it goes through (%d)", r);
    dv.stall_in = 1; dev_say(pat, 13, PK, 0);
    r = ohci_bulk(hc, &d, 1, b, 13);
    CHECK(r == -2, "STALL is -2 (%d)", r);
    CHECK(bulk_idle(), "after a stall the ED is skipped, empty and no longer halted");
    ohci_clear_halt(hc, &d, 1);
    CHECK(d.dt_in == 0, "clearing the halt puts the IN toggle back to 0");
    dv.stall_in = 0; dv.in_tog = 0;                               /* what CLEAR_FEATURE(ENDPOINT_HALT) does in the device */
    r = ohci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 13 && dv.toggle_errors == 0, "the endpoint works again (%d, toggle errors %d)", r, dv.toggle_errors);
    dv.stall_out = 1; r = ohci_bulk(hc, &d, 0, b, 31);
    CHECK(r == -2, "STALL on OUT is -2 too (%d)", r);
    dv.stall_out = 0; ohci_clear_halt(hc, &d, 0); dv.out_expect = 0;
    r = ohci_bulk(hc, &d, 0, b, 31);
    CHECK(r == 31, "OUT works again after the halt is cleared (%d)", r);
    dv.err_in = 2; dev_say(pat, 13, PK, 0);
    r = ohci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 13, "two transaction errors are retried (%d)", r);
    dv.err_in = 3; dev_say(pat, 13, PK, 0);
    r = ohci_bulk(hc, &d, 1, b, 13);
    CHECK(r == -1, "three in a row make the transfer fail with -1 (%d)", r);
    CHECK(bulk_idle(), "and the ED is idle again");
    ohci_clear_halt(hc, &d, 1); dv.err_in = 0; dv.qi = dv.qn;
    /* babble: the device sends 64 bytes where 30 were asked for */
    dev_say(pat, 64, PK, 0);
    r = ohci_bulk(hc, &d, 1, b, 30);
    CHECK(r == -1, "a device that sends more than was asked for is an error (%d)", r);
    CHECK(bulk_idle(), "and the ED is idle again");
    ohci_clear_halt(hc, &d, 1); dv.in_tog = 0; dv.qi = dv.qn;
    /* a device that never answers: the wait runs out, and nothing is left running */
    u32 t0 = delay_total;
    dv.never_in = 1;
    r = ohci_bulk(hc, &d, 1, b, 13);
    CHECK(r == -1, "a timeout is -1 (%d)", r);
    CHECK(delay_total - t0 >= 3900 && delay_total - t0 < 4200, "after about 4 seconds (%u ms)", delay_total - t0);
    CHECK(bulk_idle(), "the ED is skipped and empty");
    dv.never_in = 0; ohci_clear_halt(hc, &d, 1);
    dv.qi = dv.qn;
    dev_say(pat + 31, 13, PK, 0);
    r = ohci_bulk(hc, &d, 1, b, 13);
    CHECK(r == 13 && memcmp(b, pat + 31, 13) == 0, "and the next transfer works (%d)", r);
    CHECK(dv.toggle_errors == 0, "no toggle errors (%d)", dv.toggle_errors);
    CHECK(hc_faults == 0, "no illegal TDs (%d)", hc_faults);
}

static void test_other_sizes(void) {
    printf("other packet sizes\n");
    new_dev(32); arena_fill();
    u8 *b = abuf(0x1000);
    dev_say(pat + 3, 100, PK, 0);                                 /* 32 + 32 + 32 + 4: four packets */
    int r = ohci_bulk(hc, &d, 1, b, 4096);
    CHECK(r == 100 && memcmp(b, pat + 3, 100) == 0 && d.dt_in == 0, "32-byte packets: 100 of 4096 is four packets (%d, toggle %d)", r, d.dt_in);
    dev_say(pat, 96, PK, 1);                                      /* three full packets and the empty one */
    r = ohci_bulk(hc, &d, 1, b, 4096);
    CHECK(r == 96 && d.dt_in == 0, "32-byte packets: 96 and the zero-length one is four packets (%d, toggle %d)", r, d.dt_in);
    dev_say(pat, 32, PK, 0);
    r = ohci_bulk(hc, &d, 1, b, 32);
    CHECK(r == 32 && d.dt_in == 1 && dv.toggle_errors == 0, "one packet flips it (%d, toggle %d, toggle errors %d)", r, d.dt_in, dv.toggle_errors);
}

static void test_mixed(void) {
    printf("control and bulk transfers interleaved\n");
    new_dev(64); arena_fill();
    u8 *b = abuf(0x1000);
    u8 s[8];
    for (int round = 0; round < 6; round++) {
        memcpy(b, pat + round, 31);
        int r = ohci_bulk(hc, &d, 0, b, 31);
        CHECK(r == 31, "round %d: CBW out (%d)", round, r);
        dev_say(pat + 1000 * round, 4096, PK, 0);
        r = ohci_bulk(hc, &d, 1, b, 4096);
        CHECK(r == 4096 && memcmp(b, pat + 1000 * round, 4096) == 0, "round %d: data in (%d)", round, r);
        dev_say(pat + 7, 13, PK, 0);
        r = ohci_bulk(hc, &d, 1, b, 13);
        CHECK(r == 13, "round %d: CSW in (%d)", round, r);
        if (round % 2) {
            usb_setup_pkt(s, 0x02, 1, 0, 0x81, 0);
            r = ohci_control(hc, &d, s, 0, 0);
            CHECK(r == 0, "round %d: control request (%d)", round, r);
        }
    }
    CHECK(dv.toggle_errors == 0, "no toggle errors over six commands (%d)", dv.toggle_errors);
    CHECK(hc_faults == 0 && bulk_idle(), "no illegal TDs (%d) and the ED is idle", hc_faults);
}

int main(void) {
    for (u32 i = 0; i < sizeof pat; i++) pat[i] = (u8)((i * 7u + (i >> 8) * 13u + 3u) & 0xFFu);
    test_init();
    test_setup_bulk();
    test_control();
    test_out();
    test_in();
    test_pages();
    test_waits_and_errors();
    test_other_sizes();
    test_mixed();
    printf("host_ohci_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
