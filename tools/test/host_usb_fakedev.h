/* SPDX-License-Identifier: GPL-3.0-only */
/* host_usb_fakedev.h -- the fake USB device the EHCI and OHCI host tests talk to (tools/test/host_ehci_test.c, host_ohci_test.c). It has a control endpoint
 * (GET_DESCRIPTOR style requests, canned answers), a bulk OUT endpoint 2 that records what it gets and a bulk IN endpoint 1 that answers from a queue of
 * packets. It ENFORCES the data toggle: a packet with the wrong DATA0/DATA1 is counted in dv.toggle_errors, and every scenario ends by asserting that
 * count is still 0 (QEMU's models never look at the toggle). Include it after kernel/types.h. */
#ifndef HOST_USB_FAKEDEV_H
#define HOST_USB_FAKEDEV_H
#include <string.h>
#include "kernel/types.h"

/* ================= the fake device ================= */
typedef struct { const u8 *p; u32 n; } fpkt_t;
static struct {
    u8  addr;
    /* control endpoint */
    u8  ctl_resp[256]; u32 ctl_resp_len;
    u8  setup[8]; int ctl_stage; u32 ctl_off, ctl_total, ctl_wlen; u8 ctl_tog;     /* stage: 0 idle, 1 sending data, 2 status IN comes next, 3 status OUT comes next, 4 receiving data, 5 the data ended on a full packet and less than was asked for: a zero-length packet comes next */
    int n_setups;
    u8  ctl_out[256]; int nak_ctl; int stray_in;               /* stray_in: IN tokens that arrived when the device expected the OUT status stage */
    u8  ctl_pad_[1];                             /* what an OUT data stage delivered; true: endpoint 0 only ever NAKs */
    /* bulk OUT (endpoint 2) */
    u8  out_expect; u8 out[0x10000]; u32 out_len; int out_pkts, out_zlps;
    int nak_out, stall_out, err_out;
    /* bulk IN (endpoint 1): a queue of packets, made from messages */
    u8  in_tog; fpkt_t q[8192]; int qn, qi;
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
        if (dv.nak_ctl) return R_NAK;
        if (dv.ctl_stage == 1) {
            u32 left = dv.ctl_total - dv.ctl_off, k = left < mps ? left : mps;
            if (hc_dt != dv.ctl_tog) { dv.toggle_errors++; return R_ERR; }
            memcpy(pkt, dv.ctl_resp + dv.ctl_off, k); *n = k; dv.ctl_off += k; dv.ctl_tog ^= 1;
            if (k < mps) dv.ctl_stage = 3;                       /* a short packet ends the data stage */
            else if (dv.ctl_off == dv.ctl_total) dv.ctl_stage = (dv.ctl_total < dv.ctl_wlen) ? 5 : 3;      /* ended on a full packet: a zero-length one tells the host if it asked for more */
            return R_ACK;
        }
        if (dv.ctl_stage == 5) {
            if (hc_dt != dv.ctl_tog) { dv.toggle_errors++; return R_ERR; }
            *n = 0; dv.ctl_tog ^= 1; dv.ctl_stage = 3; return R_ACK;
        }
        if (dv.ctl_stage == 3) { dv.stray_in++; return R_STALL; }      /* the host should be sending the OUT status now: an IN token is a mistake, and the device stalls */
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
            dv.ctl_wlen = wl;
            if ((dv.setup[0] & 0x80) && wl) { dv.ctl_total = wl < dv.ctl_resp_len ? wl : dv.ctl_resp_len; dv.ctl_off = 0; dv.ctl_tog = 1; dv.ctl_stage = 1; }
            else if (wl && wl <= sizeof dv.ctl_out) { dv.ctl_total = wl; dv.ctl_off = 0; dv.ctl_tog = 1; dv.ctl_stage = 4; }      /* an OUT data stage */
            else dv.ctl_stage = 2;
            return R_ACK;
        }
        if (dv.nak_ctl) return R_NAK;
        if (dv.ctl_stage == 4) {                                /* data going out: DATA1 first, alternating */
            if (hc_dt != dv.ctl_tog) { dv.toggle_errors++; return R_ACK; }
            memcpy(dv.ctl_out + dv.ctl_off, pkt, n); dv.ctl_off += n; dv.ctl_tog ^= 1;
            if (dv.ctl_off >= dv.ctl_total) dv.ctl_stage = 2;   /* then a zero-length IN status */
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

#endif
