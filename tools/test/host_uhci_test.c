/* SPDX-License-Identifier: GPL-3.0-only */
/* host_uhci_test.c -- the UHCI driver (src/drivers/bus/usb/uhci.c) against a FAKE UHCI controller and the fake USB device of host_usb_fakedev.h.
 *
 * The fake controller is the hardware. Its registers are I/O ports, so this test supplies inw/outw/inl/outl/outb for them (and for the PCI configuration
 * mechanism the driver reads BAR4 through). Every delay_ms() the driver makes is one frame for the controller: when it is running (USBCMD.RS) it takes
 * the next entry of the frame list, follows the queue head chain, and for each queue head runs the TD its element pointer names, up to 19 transactions
 * a frame in all (12 Mbit/s). A TD is ONE transaction: the PID, address, endpoint, data toggle and maximum length come from the TD's token; a NAK leaves
 * it active (and sets the NAK bit); a stall, a babble or three bad tries retire it with the error bits and leave the queue head stuck on it; a good
 * transaction retires it, moves the queue head's element on to the TD's link, and carries on with that TD in the same frame only if the link has the
 * depth-first bit. The worst case of the specification is built in on purpose: a short IN packet on a TD with SPD retires the TD and STOPS the queue --
 * the element pointer is NOT advanced -- and the TDs behind it stay active, never run. A TD whose LS bit does not match the speed of the device gets no answer
 * (the controller would send a full-speed token to a low-speed device).
 *
 * The fake device ENFORCES the data toggle; every scenario ends by asserting that no wrong toggle was seen (QEMU's UHCI model looks at it no more than at
 * the others). tools/test/run_host_uhci.sh builds this -m32 (the driver treats a pointer as a 32-bit bus address) with ASan/UBSan and runs it. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include "kernel/types.h"
#define IO_H            /* the port I/O header would pull in inline assembly; this test supplies the port functions itself */
static char logbuf[8192]; static int loglen;                 /* what the kernel wrote to the serial port (COM1, 0x3F8) */

#define UBASE 0xC000u                                         /* where the fake controller's I/O ports are */
static u16  u_cmd, u_sts, u_intr, u_frnum; static u32 u_frbase; static u8 u_sof;
static int  u_reset_pending;
static struct { int connected, csc, ped, pedc, pr, low; } port[2];
static u32  cf8, cfg[64];

static void uhci_wr_reg(u32 r, u32 v, int bits);
static u32  uhci_rd_reg(u32 r);
static inline void outb(u16 p, u8 v) {
    if (p == 0x3F8 && loglen < (int)sizeof logbuf - 1) { logbuf[loglen++] = (char)v; logbuf[loglen] = 0; }
    else if (p >= UBASE && p < UBASE + 0x20) uhci_wr_reg(p - UBASE, v, 8);
}
static inline u8  inb(u16 p) { if (p == 0x3FD) return 0x20; if (p >= UBASE && p < UBASE + 0x20) return (u8)uhci_rd_reg(p - UBASE); return 0; }
static inline void outw(u16 p, u16 v) { if (p >= UBASE && p < UBASE + 0x20) uhci_wr_reg(p - UBASE, v, 16); }
static inline u16  inw(u16 p) { if (p >= UBASE && p < UBASE + 0x20) return (u16)uhci_rd_reg(p - UBASE); return 0; }
static inline void outl(u16 p, u32 v) {
    if (p == 0xCF8) cf8 = v;
    else if (p == 0xCFC) cfg[(cf8 & 0xFCu) / 4] = v;
    else if (p >= UBASE && p < UBASE + 0x20) uhci_wr_reg(p - UBASE, v, 32);
}
static inline u32  inl(u16 p) { if (p == 0xCFC) return cfg[(cf8 & 0xFCu) / 4]; if (p >= UBASE && p < UBASE + 0x20) return uhci_rd_reg(p - UBASE); return 0; }
static inline void io_wait(void) {}

static u32 delay_total;                                       /* milliseconds the driver asked to wait */
static void hc_tick(void);
void delay_ms(u32 ms) { delay_total += ms; for (u32 i = 0; i < ms && i < 8; i++) hc_tick(); }      /* each millisecond is a frame for the controller */
void pci_enable_bus_mastering(u8 b, u8 s, u8 f) { (void)b; (void)s; (void)f; cfg[1] |= 7u; }

#include "../../src/drivers/bus/usb/usb.c"                    /* usb_hcs[], usb_devs[], usb_cbuf, usb_mbuf */
#include "../../src/drivers/bus/usb/uhci.c"
#include "host_usb_fakedev.h"

#define RD(a)  (*(volatile u32 *)(uintptr_t)(a))
#define A(p)   ((u32)(uintptr_t)(p))

static u8 dma[0x10000] __attribute__((aligned(4096)));        /* the controller's 64 KB slice */
static u8 pat[0x10000];                                        /* a recognisable byte pattern */

static int checks, fails;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("  FAIL  line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ================= the fake controller ================= */
static u32 uhci_rd_reg(u32 r) {
    switch (r) {
    case 0x00: return u_cmd;
    case 0x02: return (u32)((u_sts & ~0x20u) | ((u_cmd & 1u) ? 0u : 0x20u));          /* HCHalted follows Run/Stop */
    case 0x04: return u_intr;
    case 0x06: return u_frnum;
    case 0x08: return u_frbase;
    case 0x0C: return u_sof;
    case 0x10: case 0x12: {
        int n = (int)(r - 0x10) / 2;
        return 0x80u | (port[n].connected ? 1u : 0) | (port[n].csc ? 2u : 0) | (port[n].ped ? 4u : 0) | (port[n].pedc ? 8u : 0)
             | ((port[n].connected && port[n].low) ? 0x100u : 0) | (port[n].pr ? 0x200u : 0);
    }
    }
    return 0;                                                  /* a port register that is not there reads 0 (no bit 7) */
}
static void uhci_wr_reg(u32 r, u32 v, int bits) {
    (void)bits;
    switch (r) {
    case 0x00: u_cmd = (u16)v; if (v & 2u) u_reset_pending = 1; break;
    case 0x02: u_sts &= (u16)~v; break;                        /* write 1 to clear */
    case 0x04: u_intr = (u16)v; break;
    case 0x06: u_frnum = (u16)(v & 0x7FFu); break;
    case 0x08: u_frbase = v; break;
    case 0x0C: u_sof = (u8)v; break;
    case 0x10: case 0x12: {
        int n = (int)(r - 0x10) / 2;
        if (v & 2u) port[n].csc = 0;
        if (v & 8u) port[n].pedc = 0;
        port[n].ped = port[n].connected ? (int)((v >> 2) & 1u) : 0;
        int pr = (int)((v >> 9) & 1u);
        if (pr) port[n].pr = 1;
        else if (port[n].pr) { port[n].pr = 0; port[n].ped = 0; }       /* the reset ends: the port is off until software enables it */
        break;
    }
    }
}

static int hc_faults;                                          /* a TD the controller could not legally run */
static int budget;
enum { RUN_STUCK = 0, RUN_NOPROG, RUN_OK, RUN_STOP };           /* a TD: could not run, NAK (still active), done and moved on, done and the queue is stopped */
static u32 fake_mps0 = 8;                                      /* the control packet size the fake device uses */
static u8  fake_dev_low;                                       /* the fake device is low speed */

static int td_run(u32 td) {
    u32 s = RD(td + 4), tok = RD(td + 8), buf = RD(td + 12);
    if (!(s & TD_ACTIVE)) return RUN_STUCK;
    u32 pid = tok & 0xFFu, addr = (tok >> 8) & 0x7Fu, ep = (tok >> 15) & 15u, dt = (tok >> 19) & 1u, maxlen = ((tok >> 21) + 1u) & 0x7FFu;
    u32 ls = (s >> 26) & 1u, spd = (s >> 29) & 1u, cerr = (s >> 27) & 3u;
    if (pid != PID_SETUP && pid != PID_IN && pid != PID_OUT) { hc_faults++; return RUN_STUCK; }
    if (cerr == 0) { hc_faults++; return RUN_STUCK; }
    if (pid == PID_SETUP && maxlen != 8) { hc_faults++; return RUN_STUCK; }      /* a SETUP packet is 8 bytes */
    u8 pkt[1024]; u32 n = 0; int r;
    if (addr != dv.addr || ls != (u32)fake_dev_low) r = R_ERR;      /* nobody answers (a wrong address, or a full-speed token to a low-speed device) */
    else if (pid == PID_IN) r = dev_in((u8)ep, fake_mps0, dt, pkt, &n);
    else {
        n = maxlen;
        for (u32 i = 0; i < n; i++) pkt[i] = *(u8 *)(uintptr_t)(buf + i);
        r = dev_out((u8)ep, pid == PID_SETUP, dt, pkt, n);
    }
    budget--;
    if (r == R_NAK) { RD(td + 4) = s | (1u << 19); return RUN_NOPROG; }
    if (r == R_STALL) { RD(td + 4) = (s & ~TD_ACTIVE) | (1u << 22); return RUN_STUCK; }
    if (r == R_ERR) {
        if (cerr > 1) { RD(td + 4) = (s & ~(3u << 27)) | ((cerr - 1u) << 27); return RUN_NOPROG; }
        RD(td + 4) = (s & ~TD_ACTIVE & ~(3u << 27)) | (1u << 18) | (1u << 22);                   /* out of tries: time-out, stalled */
        return RUN_STUCK;
    }
    if (pid == PID_IN) {
        if (n > maxlen) { RD(td + 4) = (s & ~TD_ACTIVE) | (1u << 20); return RUN_STUCK; }          /* babble */
        for (u32 i = 0; i < n; i++) *(u8 *)(uintptr_t)(buf + i) = pkt[i];
    }
    s = (s & ~TD_ACTIVE & ~0x7FFu & ~(1u << 19)) | (n ? ((n - 1u) & 0x7FFu) : 0x7FFu);
    RD(td + 4) = s;
    if (pid == PID_IN && n < maxlen && spd) return RUN_STOP;   /* a short packet on an SPD TD: the queue stops here, the element pointer stays */
    return RUN_OK;
}

static int slow_advance;                                       /* the queue head's element pointer moves on one frame AFTER the TD is retired (a real controller writes them one after the other) */
static u32 pend_qh, pend_link;

static void run_qh(u32 qh) {
    for (int guard = 0; guard < 64 && budget > 0; guard++) {
        u32 el = RD(qh + 4);
        if (el & 1u) return;
        u32 td = el & ~0xFu;
        int r = td_run(td);
        if (r == RUN_OK) {
            u32 link = RD(td);
            if (slow_advance) { pend_qh = qh; pend_link = link; return; }
            RD(qh + 4) = link;                                 /* the element pointer moves on to the TD's link */
            if (!(link & 1u) && (link & 4u) && !(link & 2u)) continue;      /* depth-first: the next TD in this frame */
            return;
        }
        return;                                                /* NAK, error or STOP: this queue is done for this frame */
    }
}

static void run_frame(void) {
    u32 ptr = RD(u_frbase + 4u * (u_frnum & 1023u));
    budget = 19;
    for (int guard = 0; guard < 16 && budget > 0; guard++) {
        if (ptr & 1u) break;
        if (!(ptr & 2u)) break;                                /* a TD straight in the frame list is not used by this driver */
        u32 qh = ptr & ~0xFu;
        run_qh(qh);
        ptr = RD(qh);
    }
}

static void hc_tick(void) {
    if (pend_qh) { RD(pend_qh + 4) = pend_link; pend_qh = 0; }
    if (u_reset_pending) { u_reset_pending = 0; u_cmd = 0; u_sts = 0; u_frnum = 0; }          /* HostControllerReset ends */
    if (u_cmd & 1u) { u_frnum = (u16)((u_frnum + 1u) & 0x7FFu); if (u_frbase) run_frame(); }
}

/* ================= the scenarios ================= */
static usb_hc_t *hc;
static usb_dev_t d;

static void new_dev(int low) {
    dev_reset();
    memset(&d, 0, sizeof d);
    d.present = 1; d.hc = 0; d.speed = low ? USB_SPEED_LOW : USB_SPEED_FULL; d.addr = 1; d.mps0 = 8;
    fake_dev_low = (u8)low; fake_mps0 = 8;
}
static u32 ctl_qh(void) { return hc->dma + UHCI_QH_CTL; }
static u32 int_qh(int n) { return hc->dma + UHCI_INT_BASE + 0x100u * (u32)n; }

static void test_init(void) {
    printf("init and the schedule\n");
    memset(dma, 0, sizeof dma);
    memset(cfg, 0, sizeof cfg); cfg[0x20 / 4] = UBASE | 1u; cfg[0xC0 / 4] = 0x2000u | 0x8F00u;
    memset(port, 0, sizeof port);
    u_cmd = u_sts = u_intr = u_frnum = 0; u_frbase = 0; u_sof = 0;
    hc = &usb_hcs[0]; memset(hc, 0, sizeof *hc);
    hc->type = USB_HC_UHCI; hc->idx = 0; hc->dma = A(dma);
    pci_device_t pd; memset(&pd, 0, sizeof pd);
    int ok = uhci_init(hc, &pd);
    CHECK(ok == 1, "uhci_init returned %d", ok);
    CHECK(hc->mmio == UBASE && hc->nports == 2, "I/O base %x, %d ports", hc->mmio, hc->nports);
    CHECK((u_cmd & 0xC1u) == 0xC1u, "run, configured, 64-byte packets (cmd %04x)", u_cmd);
    CHECK(u_frbase == hc->dma && (u_frbase & 0xFFFu) == 0, "the frame list base is the slice start, 4 KB aligned (%08x)", u_frbase);
    CHECK(u_intr == 0, "no interrupt sources");
    CHECK((cfg[0xC0 / 4] & 0xFFFFu) == 0, "the BIOS legacy support register is cleared (%08x)", cfg[0xC0 / 4]);
    int all = 1;
    for (u32 i = 0; i < 1024; i++) if (RD(hc->dma + 4u * i) != (int_qh(0) | 2u)) all = 0;
    CHECK(all, "all 1024 frame list entries lead to interrupt QH 0");
    CHECK(RD(int_qh(0)) == (int_qh(1) | 2u) && RD(int_qh(1)) == (int_qh(2) | 2u) && RD(int_qh(2)) == (int_qh(3) | 2u) && RD(int_qh(3)) == (ctl_qh() | 2u),
          "the interrupt queue heads chain on to the control one");
    CHECK(RD(ctl_qh()) == 1u && RD(ctl_qh() + 4) == 1u, "the control QH ends the chain and is empty");
    CHECK((RD(int_qh(0) + 4) & 1u) && (RD(int_qh(3) + 4) & 1u), "unused interrupt queue heads are empty");
    CHECK(((RD(int_qh(0)) >> 1) & 1u) == 1u, "links to queue heads carry the Q bit");
}

static void test_ports(void) {
    printf("root ports\n");
    int speed = 0;
    CHECK(uhci_port_scan(hc, 0, 1, &speed) == 0, "an empty port, first scan: nothing");
    port[0].connected = 1; port[0].csc = 1; port[0].low = 0;
    int r = uhci_port_scan(hc, 0, 0, &speed);
    CHECK(r == 1 && speed == USB_SPEED_FULL, "a full-speed device is found (%d, speed %d)", r, speed);
    CHECK(port[0].ped && !port[0].csc && !port[0].pedc && !port[0].pr, "the port is enabled, reset is over, the change bits are clear (ped %d csc %d)", port[0].ped, port[0].csc);
    CHECK(uhci_port_scan(hc, 0, 0, &speed) == 0, "nothing new on the next scan");
    port[0].connected = 0; port[0].ped = 0; port[0].csc = 1;
    CHECK(uhci_port_scan(hc, 0, 0, &speed) == 2, "unplugging is reported");
    CHECK(uhci_port_scan(hc, 0, 0, &speed) == 0, "and only once");
    port[1].connected = 1; port[1].csc = 1; port[1].low = 1;
    r = uhci_port_scan(hc, 1, 0, &speed);
    CHECK(r == 1 && speed == USB_SPEED_LOW, "a low-speed device on the second port is found as low speed (%d, speed %d)", r, speed);
    port[1].connected = 0; port[1].ped = 0; port[1].csc = 1; uhci_port_scan(hc, 1, 0, &speed);
    port[0].connected = 1; port[0].csc = 0; port[0].low = 0;                     /* already there at start-up: the first scan must find it without a change bit */
    r = uhci_port_scan(hc, 0, 1, &speed);
    CHECK(r == 1, "a device that was plugged in before the start is found by the first scan (%d)", r);
    port[0].connected = 0; port[0].ped = 0; port[0].csc = 1; uhci_port_scan(hc, 0, 0, &speed);
}

static void test_control(int low) {
    printf(low ? "control transfers, low-speed device\n" : "control transfers\n");
    new_dev(low);
    for (int i = 0; i < 18; i++) dv.ctl_resp[i] = (u8)(0x40 + i);
    dv.ctl_resp_len = 18;
    u8 s[8]; usb_setup_pkt(s, 0x80, 6, 0x0100, 0, 18);
    memset(usb_cbuf, 0, sizeof usb_cbuf);
    int r = uhci_control(hc, &d, s, 18, 1);
    CHECK(r == 18 && memcmp(usb_cbuf, dv.ctl_resp, 18) == 0, "GET_DESCRIPTOR 18: three packets of 8, 8 and 2 (%d)", r);
    CHECK(dv.n_setups == 1 && memcmp(dv.setup, s, 8) == 0, "the device saw the SETUP packet");
    usb_setup_pkt(s, 0x80, 6, 0x0100, 0, 8);
    r = uhci_control(hc, &d, s, 8, 1);
    CHECK(r == 8 && memcmp(usb_cbuf, dv.ctl_resp, 8) == 0, "the first 8 bytes only (one full packet, then a zero-length OUT status) (%d)", r);
    usb_setup_pkt(s, 0x00, 9, 1, 0, 0);
    r = uhci_control(hc, &d, s, 0, 0);
    CHECK(r == 0, "SET_CONFIGURATION (no data stage) (%d)", r);
    for (int i = 0; i < 100; i++) dv.ctl_resp[i] = (u8)(i * 3 + 1);
    dv.ctl_resp_len = 100;
    usb_setup_pkt(s, 0x80, 6, 0x0200, 0, 100);
    u32 t0 = delay_total;
    r = uhci_control(hc, &d, s, 100, 1);
    CHECK(r == 100 && memcmp(usb_cbuf, dv.ctl_resp, 100) == 0, "100 bytes in thirteen packets, the last one short (%d)", r);
    CHECK(delay_total - t0 <= 8, "thirteen TDs run in a few frames, depth-first, not one frame each (%u ms)", delay_total - t0);
    /* the device has less than was asked for: the short packet stops the queue (the controller does not move the element pointer on), and the status stage still runs */
    dv.ctl_resp_len = 18;
    usb_setup_pkt(s, 0x80, 6, 0x0100, 0, 64);
    memset(usb_cbuf, 0, sizeof usb_cbuf);
    r = uhci_control(hc, &d, s, 64, 1);
    CHECK(r == 18 && memcmp(usb_cbuf, dv.ctl_resp, 18) == 0, "64 asked, 18 sent: a short packet ends the data stage and the transfer still completes (%d)", r);
    CHECK(dv.stray_in == 0, "and no IN token reached the device during its status stage (%d): the short packet stopped the queue", dv.stray_in);
    dv.ctl_resp_len = 16;                                         /* 16 = two full packets: the device ends it with a zero-length packet when more is asked for */
    usb_setup_pkt(s, 0x80, 6, 0x0100, 0, 24);
    r = uhci_control(hc, &d, s, 24, 1);
    CHECK(r == 16, "24 asked, 16 sent in two full packets: the data stage ends by length (%d)", r);
    /* data going out: a class request with a data stage */
    usb_setup_pkt(s, 0x21, 9, 0x0200, 0, 20);
    memcpy(usb_cbuf, pat, 20);
    r = uhci_control(hc, &d, s, 20, 0);
    CHECK(r == 20 && memcmp(dv.ctl_out, pat, 20) == 0, "a class request with 20 bytes going out: three packets of 8, 8 and 4 (%d)", r);
    CHECK(dv.toggle_errors == 0, "no toggle errors (%d)", dv.toggle_errors);
    CHECK((RD(ctl_qh() + 4) & 1u), "the control QH is empty afterwards");
    CHECK(hc_faults == 0, "no illegal TDs (%d)", hc_faults);
}

static void test_control_mps64(void) {
    printf("control transfers with 64-byte packets\n");
    new_dev(0);
    d.mps0 = 64; fake_mps0 = 64;
    for (int i = 0; i < 200; i++) dv.ctl_resp[i] = (u8)(i * 5 + 2);
    dv.ctl_resp_len = 200;
    u8 s[8]; usb_setup_pkt(s, 0x80, 6, 0x0200, 0, 200);
    memset(usb_cbuf, 0, sizeof usb_cbuf);
    int r = uhci_control(hc, &d, s, 200, 1);
    CHECK(r == 200 && memcmp(usb_cbuf, dv.ctl_resp, 200) == 0, "200 bytes in packets of 64, 64, 64 and 8 (%d)", r);
    usb_setup_pkt(s, 0x80, 6, 0x0100, 0, 64);
    dv.ctl_resp_len = 64;
    r = uhci_control(hc, &d, s, 64, 1);
    CHECK(r == 64 && memcmp(usb_cbuf, dv.ctl_resp, 64) == 0, "exactly one full packet (%d)", r);
    CHECK(dv.toggle_errors == 0 && dv.stray_in == 0, "no toggle errors (%d), no stray IN tokens (%d)", dv.toggle_errors, dv.stray_in);
    d.mps0 = 8; fake_mps0 = 8;
}

static void test_control_errors(void) {
    printf("a control transfer that fails\n");
    new_dev(0);
    for (int i = 0; i < 18; i++) dv.ctl_resp[i] = (u8)(0x40 + i);
    dv.ctl_resp_len = 18;
    u8 s[8]; usb_setup_pkt(s, 0x80, 6, 0x0100, 0, 18);
    d.addr = 5;                                                   /* nobody has this address */
    u32 t0 = delay_total;
    int r = uhci_control(hc, &d, s, 18, 1);
    CHECK(r == -1, "no answer: -1 (%d)", r);
    CHECK(delay_total - t0 < 50, "and quickly: three tries, not a timeout (%u ms)", delay_total - t0);
    CHECK((RD(ctl_qh() + 4) & 1u), "the control QH is emptied");
    CHECK(!(RD(hc->dma + UHCI_TD_CTL + 4) & TD_ACTIVE), "and the TD is not left active");
    d.addr = 1;
    r = uhci_control(hc, &d, s, 18, 1);
    CHECK(r == 18 && memcmp(usb_cbuf, dv.ctl_resp, 18) == 0, "the next transfer works (%d)", r);
    /* a device that NAKs for ever: the 1 s wait runs out and nothing is left active */
    dv.nak_ctl = 1;
    t0 = delay_total;
    r = uhci_control(hc, &d, s, 18, 1);
    CHECK(r == -1, "a device that only NAKs: -1 (%d)", r);
    CHECK(delay_total - t0 >= 900 && delay_total - t0 < 1200, "after about a second (%u ms)", delay_total - t0);
    CHECK((RD(ctl_qh() + 4) & 1u) && !(RD(hc->dma + UHCI_TD_CTL + 16 + 4) & TD_ACTIVE), "the QH is empty and the data TD that was NAKed is not active");
    dv.nak_ctl = 0; dv.ctl_stage = 0;
    r = uhci_control(hc, &d, s, 18, 1);
    CHECK(r == 18, "and the next transfer works (%d)", r);
    CHECK(dv.toggle_errors == 0 && hc_faults == 0, "no toggle errors (%d), no illegal TDs (%d)", dv.toggle_errors, hc_faults);
}

static void test_interrupt(int low) {
    printf(low ? "interrupt endpoint, low-speed device\n" : "interrupt endpoint\n");
    slow_advance = 0;
    new_dev(low);
    d.ep = 1; d.ep_mps = 8; d.rlen = 8; d.hid = HID_KBD;
    int ok = uhci_setup_intr(hc, &d);
    CHECK(ok == 1 && d.slot == 0, "set up (slot %d)", d.slot);
    u8 buf[64];
    CHECK((RD(int_qh(0) + 4) & 1u) == 0, "the queue head has an element");
    for (int i = 0; i < 20; i++) delay_ms(1);
    CHECK(uhci_intr_poll(hc, &d, buf) == -1, "a device with nothing to say: -1, and it stays that way");
    CHECK(d.dead == 0, "the NAKs are not errors");
    /* three keyboard reports, then a short one */
    static const u8 rep[3][8] = { {0,0,4,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {2,0,5,0,0,0,0,0} };
    for (int k = 0; k < 3; k++) {
        dev_say(rep[k], 8, 8, 0);
        int n = -1;
        for (int i = 0; i < 30 && n < 0; i++) { delay_ms(1); n = uhci_intr_poll(hc, &d, buf); }
        CHECK(n == 8 && memcmp(buf, rep[k], 8) == 0, "report %d arrives (%d bytes)", k, n);
        CHECK(d.dt_in == (u8)((k + 1) & 1), "the toggle moved on (%d)", d.dt_in);
    }
    dev_say(pat, 3, 8, 0);                                         /* a short report */
    int n = -1;
    for (int i = 0; i < 30 && n < 0; i++) { delay_ms(1); n = uhci_intr_poll(hc, &d, buf); }
    CHECK(n == 3 && memcmp(buf, pat, 3) == 0, "a 3-byte report on an 8-byte endpoint (%d)", n);
    CHECK(dv.toggle_errors == 0, "no toggle errors over four reports (%d)", dv.toggle_errors);
    for (int i = 0; i < 10; i++) delay_ms(1);
    CHECK(uhci_intr_poll(hc, &d, buf) == -1 && d.dead == 0, "and quiet again");
    /* the device stalls the endpoint */
    dv.stall_in = 1;
    for (int i = 0; i < 10; i++) delay_ms(1);
    int r = uhci_intr_poll(hc, &d, buf);
    CHECK(r == -1 && d.dead == 1, "a stalled endpoint marks the device dead (%d, dead %d)", r, d.dead);
    uhci_release(hc, &d);
    CHECK((RD(int_qh(0) + 4) & 1u), "releasing empties the queue head");
    dv.stall_in = 0;
    new_dev(low);
    d.ep = 1; d.ep_mps = 8; d.rlen = 8; d.hid = HID_KBD;
    CHECK(uhci_setup_intr(hc, &d) == 1 && d.slot == 0, "the slot can be used again");
    uhci_release(hc, &d);
    CHECK(hc_faults == 0, "no illegal TDs (%d)", hc_faults);
}

static void test_interrupt_late_advance(void) {
    printf("interrupt endpoint, controller moves the queue head on a frame late\n");
    new_dev(0);
    slow_advance = 1;
    d.ep = 1; d.ep_mps = 8; d.rlen = 8; d.hid = HID_KBD;
    uhci_setup_intr(hc, &d);
    u8 buf[64];
    static const u8 rep[4][8] = { {0,0,4,0,0,0,0,0}, {0,0,0,0,0,0,0,0}, {2,0,5,0,0,0,0,0}, {0,0,0,0,0,0,0,0} };
    for (int k = 0; k < 4; k++) {
        dev_say(rep[k], 8, 8, 0);
        int n = -1;
        for (int i = 0; i < 40 && n < 0; i++) { delay_ms(1); n = uhci_intr_poll(hc, &d, buf); }
        CHECK(n == 8 && memcmp(buf, rep[k], 8) == 0, "report %d arrives although the queue head moves on late (%d)", k, n);
    }
    CHECK(dv.toggle_errors == 0, "no toggle errors (%d)", dv.toggle_errors);
    uhci_release(hc, &d);
    slow_advance = 0; pend_qh = 0;
}

static void test_slots(void) {
    printf("interrupt slots\n");
    usb_dev_t t[5]; memset(t, 0, sizeof t);
    new_dev(0);
    int got[5];
    for (int i = 0; i < 5; i++) { t[i].addr = 1; t[i].speed = USB_SPEED_FULL; t[i].ep = 1; t[i].rlen = 8; got[i] = uhci_setup_intr(hc, &t[i]); }
    CHECK(got[0] && got[1] && got[2] && got[3] && !got[4], "four devices fit, the fifth does not (%d %d %d %d %d)", got[0], got[1], got[2], got[3], got[4]);
    CHECK(t[0].slot == 0 && t[1].slot == 1 && t[2].slot == 2 && t[3].slot == 3, "slots 0..3");
    uhci_release(hc, &t[1]);
    t[4].addr = 1; t[4].speed = USB_SPEED_FULL; t[4].ep = 1; t[4].rlen = 8;
    CHECK(uhci_setup_intr(hc, &t[4]) == 1 && t[4].slot == 1, "a released slot is handed out again");
    for (int i = 0; i < 5; i++) if (i != 1) uhci_release(hc, &t[i]);
}

int main(void) {
    for (u32 i = 0; i < sizeof pat; i++) pat[i] = (u8)((i * 7u + (i >> 8) * 13u + 3u) & 0xFFu);
    test_init();
    test_ports();
    test_control(0);
    test_control(1);
    test_control_mps64();
    test_control_errors();
    test_interrupt(0);
    test_interrupt(1);
    test_interrupt_late_advance();
    test_slots();
    printf("host_uhci_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
