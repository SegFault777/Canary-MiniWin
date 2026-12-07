/* SPDX-License-Identifier: GPL-3.0-only */
/* uhci.c -- the definitions of drivers/bus/usb/uhci.h (the UHCI host controller: keyboards, mice and tablets; 1.1-alpha-15-l). */
#include "drivers/bus/usb/uhci.h"
#include "arch/i386/cpu/delay.h"
#include "arch/i386/cpu/io.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/bus/pci/pci.h"
#include "drivers/bus/usb/usb.h"
#include "kernel/types.h"

static uhci_t uhci_st[MW_USB_HC_MAX];

/* the registers are 16-bit I/O ports (FRBASEADD is 32-bit, SOFMOD 8-bit) */
#define U_CMD     0x00u
#define U_STS     0x02u
#define U_INTR    0x04u
#define U_FRNUM   0x06u
#define U_FRBASE  0x08u
#define U_SOFMOD  0x0Cu
#define U_PORT(n) (0x10u + 2u * (u32)(n))

/* a TD: link pointer, control and status, token, buffer pointer (the hardware part; 16 bytes) */
#define TD_ACTIVE   (1u << 23)
#define TD_ERRORS   0x00760000u         /* bit-stuff (17), CRC / time-out (18), babble (20), data buffer (21), stalled (22): NAK (19) is not an error, the TD just stays active */
#define TD_TERM     1u
#define TD_DEPTH    4u                  /* Vf: after this TD carry on with its link in the same frame */
#define PID_SETUP   0x2Du
#define PID_IN      0x69u
#define PID_OUT     0xE1u

static inline u32 td_ctrl(u32 ls, u32 spd) { return TD_ACTIVE | (3u << 27) | (ls << 26) | (spd << 29); }          /* three error tries */
static inline u32 td_token(u32 pid, u32 addr, u32 ep, u32 dt, u32 len) { return pid | (addr << 8) | (ep << 15) | (dt << 19) | ((len ? len - 1u : 0x7FFu) << 21); }
static inline u32 td_actlen(u32 s) { return (s + 1u) & 0x7FFu; }                   /* the field holds the length minus one; 0x7FF means none */
static inline u32 td_maxlen(u32 t) { return ((t >> 21) + 1u) & 0x7FFu; }

static void td_set(u32 td, u32 link, u32 ctrl, u32 token, u32 buf) {
    usb_wr32(td, link);
    usb_wr32(td + 8, token);
    usb_wr32(td + 12, buf);
    USB_BARRIER();
    usb_wr32(td + 4, ctrl);                                          /* Active last */
}

int uhci_init(usb_hc_t *hc, pci_device_t *pd) {
    uhci_t *u = &uhci_st[hc->idx];
    u32 bar = pci_config_read32(pd->bus, pd->slot, pd->func, 0x20);  /* BAR4: the I/O ports (bar0 is unused on UHCI) */
    if (!(bar & 1u)) return 0;
    u32 b = bar & 0xFFFCu;
    if (!b) return 0;
    hc->mmio = b; u->base = b;
    pci_enable_bus_mastering(pd->bus, pd->slot, pd->func);

    /* The BIOS may be emulating a PS/2 keyboard from this controller through SMIs (USBLEGSUP, config 0xC0): clear its status bits and turn every source off. */
    u32 lg = pci_config_read32(pd->bus, pd->slot, pd->func, 0xC0) & 0xFFFF0000u;
    pci_config_write32(pd->bus, pd->slot, pd->func, 0xC0, lg | 0x8F00u);
    pci_config_write32(pd->bus, pd->slot, pd->func, 0xC0, lg);

    outw((u16)(b + U_CMD), 0);                                       /* stop */
    for (int i = 0; i < 30 && !(inw((u16)(b + U_STS)) & 0x20u); i++) delay_ms(1);
    outw((u16)(b + U_CMD), 0x0004u);                                 /* GlobalReset: resets the bus and every device on it */
    delay_ms(50);
    outw((u16)(b + U_CMD), 0);
    delay_ms(10);
    outw((u16)(b + U_CMD), 0x0002u);                                 /* HostControllerReset */
    for (int i = 0; i < 100 && (inw((u16)(b + U_CMD)) & 2u); i++) delay_ms(1);
    if (inw((u16)(b + U_CMD)) & 2u) { usb_log("UHCI: reset did not finish"); return 0; }

    /* the schedule: 1024 frames, all leading to  interrupt QH 0 -> 1 -> 2 -> 3 -> control QH -> end */
    usb_zero((void *)hc->dma, 0x3000);
    u32 ctl = hc->dma + UHCI_QH_CTL, q0 = hc->dma + UHCI_INT_BASE;
    usb_wr32(ctl, TD_TERM); usb_wr32(ctl + 4, TD_TERM);
    usb_wr32(hc->dma + UHCI_QH_BULK, TD_TERM); usb_wr32(hc->dma + UHCI_QH_BULK + 4, TD_TERM);
    for (u32 n = 0; n < UHCI_MAX_INT; n++) {
        u32 qh = q0 + 0x100u * n;
        usb_wr32(qh, (n + 1 < UHCI_MAX_INT ? q0 + 0x100u * (n + 1) : ctl) | 2u);      /* link to the next queue head (Q = 1) */
        usb_wr32(qh + 4, TD_TERM);                                   /* nothing queued */
    }
    for (u32 i = 0; i < 1024; i++) usb_wr32(hc->dma + UHCI_FL + 4u * i, q0 | 2u);
    USB_BARRIER();
    outl((u16)(b + U_FRBASE), hc->dma + UHCI_FL);
    outw((u16)(b + U_FRNUM), 0);
    outb((u16)(b + U_SOFMOD), 0x40);
    outw((u16)(b + U_INTR), 0);                                      /* polled: no interrupt sources */
    outw((u16)(b + U_STS), 0x3Fu);
    outw((u16)(b + U_CMD), 0x00C1u);                                 /* run, configured, 64-byte packets */
    for (int i = 0; i < 50 && (inw((u16)(b + U_STS)) & 0x20u); i++) delay_ms(1);
    if (inw((u16)(b + U_STS)) & 0x20u) { usb_log("UHCI: did not start"); return 0; }

    int n = 0;                                                       /* how many root ports: the bit that always reads 1 (bit 7) says a port register is there */
    for (; n < 8; n++) { u16 v = inw((u16)(b + U_PORT(n))); if (!(v & 0x80u) || v == 0xFFFFu) break; }
    if (n == 0) { usb_log("UHCI: no root ports"); return 0; }
    hc->nports = (u8)n;
    delay_ms(50);
    return 1;
}

int uhci_port_scan(usb_hc_t *hc, int port, int first, int *speed) {
    u32 reg = hc->mmio + U_PORT(port);
    u16 ps = inw((u16)reg);
    if (ps == 0xFFFFu) return 0;
    u32 csc = ps & 2u;
    if (ps & 0x000Au) outw((u16)reg, (u16)((ps & 4u) | (ps & 0x000Au)));        /* clear the change bits, leave the enable bit as it is */
    if (!csc && !first) return 0;
    if (!(ps & 1u)) return csc ? 2 : 0;                              /* nothing connected (any more) */
    outw((u16)reg, 0x0200u);                                         /* PortReset */
    delay_ms(50);
    outw((u16)reg, 0);
    delay_ms(10);
    for (int i = 0; i < 10; i++) {                                   /* switch the port on */
        ps = inw((u16)reg);
        if (ps & 4u) break;
        outw((u16)reg, 0x0004u);
        delay_ms(2);
    }
    ps = inw((u16)reg);
    outw((u16)reg, (u16)(0x000Au | (ps & 4u)));                      /* clear the change bits the reset produced, leaving the enable bit as it is */
    ps = inw((u16)reg);
    if (!(ps & 1u) || !(ps & 4u)) return 0;
    *speed = (ps & 0x0100u) ? USB_SPEED_LOW : USB_SPEED_FULL;
    return 1;
}

int uhci_address(usb_hc_t *hc, usb_dev_t *d) {
    (void)hc;
    d->mps0 = 8;
    return 1;                                                        /* SET_ADDRESS is core.c's job */
}

/* Point the control QH at the chain of `n` TDs that starts at `first` (they are 16 bytes apart) and wait until every one has retired. 0 on success with the
 * bytes that moved in *got (a short IN packet ends the stage: the TDs after it are never run), -1 on an error or after 1 s. The QH is left empty. */
static int uhci_stage(usb_hc_t *hc, u32 first, int n, u32 *got_out) {
    u32 qh = hc->dma + UHCI_QH_CTL;
    usb_wr32(qh + 4, first);
    int res = -1;
    for (int i = 0; i < 1000; i++) {
        int st = 0;                                                  /* 0 still running, 1 finished, -1 error */
        u32 got = 0;
        for (int k = 0; k < n; k++) {
            u32 td = first + 16u * (u32)k, s = usb_rd32(td + 4);
            if (s & TD_ACTIVE) break;
            if (s & TD_ERRORS) { st = -1; break; }
            u32 al = td_actlen(s);
            got += al;
            if (al < td_maxlen(usb_rd32(td + 8)) || k == n - 1) { st = 1; break; }
        }
        if (st) { if (st > 0) { *got_out = got; res = 0; } break; }
        delay_ms(1);
    }
    usb_wr32(qh + 4, TD_TERM);                                       /* whatever happened, the queue is empty now */
    if (res < 0) for (int k = 0; k < n; k++) usb_wr32(first + 16u * (u32)k + 4, 0);      /* and nothing may still be active in it */
    return res;
}

int uhci_control(usb_hc_t *hc, usb_dev_t *d, const u8 *setup, u16 len, int in) {
    u32 td0 = hc->dma + UHCI_TD_CTL, sb = hc->dma + UHCI_SETUP;
    u32 ls = d->speed == USB_SPEED_LOW, mps = d->mps0 ? d->mps0 : 8, addr = d->addr;
    u32 nd = len ? ((u32)len + mps - 1u) / mps : 0;
    if (nd + 2u > UHCI_CTL_TDS) return -1;
    for (int i = 0; i < 8; i++) *(volatile u8 *)(sb + (u32)i) = setup[i];
    u32 got = 0;

    td_set(td0, TD_TERM, td_ctrl(ls, 0), td_token(PID_SETUP, addr, 0, 0, 8), sb);                        /* SETUP, DATA0 */
    if (uhci_stage(hc, td0, 1, &got) < 0) return -1;

    got = 0;
    if (len) {
        u32 dt = 1;                                                  /* the data stage starts on DATA1 and alternates */
        for (u32 k = 0; k < nd; k++) {
            u32 chunk = (u32)len - k * mps < mps ? (u32)len - k * mps : mps, td = td0 + 16u * (1u + k);
            td_set(td, k + 1 < nd ? ((td + 16u) | TD_DEPTH) : TD_TERM, td_ctrl(ls, in ? 1u : 0u),
                   td_token(in ? PID_IN : PID_OUT, addr, 0, dt, chunk), (u32)(unsigned long)usb_cbuf + k * mps);
            dt ^= 1u;
        }
        if (uhci_stage(hc, td0 + 16u, (int)nd, &got) < 0) return -1;
    }

    u32 st = td0 + 16u * (1u + nd), dummy = 0;                       /* STATUS: the other direction, no data, DATA1 */
    td_set(st, TD_TERM, td_ctrl(ls, 0), td_token((in && len) ? PID_OUT : PID_IN, addr, 0, 1, 0), 0);
    if (uhci_stage(hc, st, 1, &dummy) < 0) return -1;
    return (int)got;
}

int uhci_setup_intr(usb_hc_t *hc, usb_dev_t *d) {
    uhci_t *u = &uhci_st[hc->idx];
    int n = -1;
    for (int i = 0; i < UHCI_MAX_INT; i++) if (!u->used[i]) { n = i; break; }
    if (n < 0) return 0;
    u->used[n] = 1; d->slot = (u8)n; d->dt_in = 0;
    u32 base = hc->dma + UHCI_INT_BASE + 0x100u * (u32)n, qh = base, td = base + 0x10, rb = base + 0x40;
    td_set(td, TD_TERM, td_ctrl(d->speed == USB_SPEED_LOW, 0), td_token(PID_IN, d->addr, d->ep, 0, d->rlen), rb);
    USB_BARRIER();
    usb_wr32(qh + 4, td);                                            /* the controller starts offering the endpoint an IN token every frame */
    return 1;
}

int uhci_intr_poll(usb_hc_t *hc, usb_dev_t *d, u8 *buf) {
    u32 base = hc->dma + UHCI_INT_BASE + 0x100u * (u32)d->slot, qh = base, td = base + 0x10, rb = base + 0x40;
    u32 s = usb_rd32(td + 4);
    if (s & TD_ACTIVE) return -1;                                    /* the device has nothing to say yet (it NAKs) */
    if (s & TD_ERRORS) { d->dead = 1; return -1; }
    if (usb_rd32(qh + 4) != TD_TERM) return -1;                      /* the controller has retired the TD but not yet moved the queue head on: look again next pass */
    u32 got = td_actlen(s);
    for (u32 i = 0; i < got && i < 64; i++) buf[i] = *(volatile u8 *)(rb + i);
    d->dt_in ^= 1u;                                                  /* that packet was accepted: the next one carries the other toggle */
    td_set(td, TD_TERM, td_ctrl(d->speed == USB_SPEED_LOW, 0), td_token(PID_IN, d->addr, d->ep, d->dt_in, d->rlen), rb);
    USB_BARRIER();
    usb_wr32(qh + 4, td);
    return (int)got;
}

void uhci_release(usb_hc_t *hc, usb_dev_t *d) {
    uhci_t *u = &uhci_st[hc->idx];
    u32 base = hc->dma + UHCI_INT_BASE + 0x100u * (u32)d->slot;
    usb_wr32(base + 4, TD_TERM);                                     /* the queue head is empty from now on */
    usb_wr32(base + 0x10 + 4, 0);
    u->used[d->slot] = 0;
}
