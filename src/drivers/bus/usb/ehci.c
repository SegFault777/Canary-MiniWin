/* SPDX-License-Identifier: GPL-3.0-only */
/* ehci.c -- the definitions of drivers/bus/usb/ehci.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/bus/usb/ehci.h"
#include "arch/i386/cpu/delay.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/bus/pci/pci.h"
#include "drivers/bus/usb/usb.h"
#include "kernel/types.h"

static ehci_t ehci_st[MW_USB_HC_MAX];

static void ehci_zero_qtd(u32 q) { usb_zero((void *)q, 32); usb_wr32(q, 1); usb_wr32(q + 4, 1); }

static int ehci_wait(u32 reg, u32 mask, u32 want, int ms) {
    for (int i = 0; i < ms; i++) {
        if ((usb_rd32(reg) & mask) == want) return 1;
        delay_ms(1);
    }
    return (usb_rd32(reg) & mask) == want;
}

int ehci_init(usb_hc_t *hc, pci_device_t *pd) {
    ehci_t *e = &ehci_st[hc->idx];
    if ((pd->bar0 & 1u) || ((pd->bar0 >> 1) & 3u) == 2u) { if ((pd->bar0 & 1u) || pd->bar1) { usb_log("EHCI: register BAR not below 4 GB, skipped"); return 0; } }
    hc->mmio = pd->bar0 & ~0xFu;
    if (!hc->mmio) return 0;
    pci_enable_bus_mastering(pd->bus, pd->slot, pd->func);
    u32 m = hc->mmio, caplen = usb_rd8(m);
    u32 hcs = usb_rd32(m + 4), hcc = usb_rd32(m + 8);
    e->op = m + caplen;
    hc->nports = (u8)(hcs & 0xF);

    /* BIOS hand-off through PCI config space (EECP): the legacy-support capability has a BIOS-owned and an OS-owned bit */
    u32 eecp = (hcc >> 8) & 0xFFu;
    for (int guard = 0; eecp >= 0x40 && guard < 16; guard++) {
        u32 cap = pci_config_read32(pd->bus, pd->slot, pd->func, (u8)eecp);
        if ((cap & 0xFF) == 1) {
            if (cap & (1u << 16)) {
                pci_config_write32(pd->bus, pd->slot, pd->func, (u8)eecp, cap | (1u << 24));
                for (int i = 0; i < 1000 && (pci_config_read32(pd->bus, pd->slot, pd->func, (u8)eecp) & (1u << 16)); i++) delay_ms(1);
            }
            pci_config_write32(pd->bus, pd->slot, pd->func, (u8)(eecp + 4), 0);
        }
        eecp = (cap >> 8) & 0xFFu;
    }

    u32 cmd = usb_rd32(e->op);
    if (cmd & 1u) { usb_wr32(e->op, cmd & ~1u); ehci_wait(e->op + 4, 1u << 12, 1u << 12, 200); }
    usb_wr32(e->op, 2u);
    if (!ehci_wait(e->op, 2u, 0, 500)) { usb_log("EHCI: reset did not finish"); return 0; }

    usb_zero((void *)hc->dma, 0x4000);
    u32 anchor = hc->dma + EHCI_ANCHOR;
    usb_wr32(anchor, 1u | 2u); usb_wr32(anchor + 4, (2u << 12)); usb_wr32(anchor + 8, 0);
    usb_wr32(anchor + 16, 1); usb_wr32(anchor + 20, 1); usb_wr32(anchor + 24, 0x40u);   /* a QH that is empty and halted: skipped */
    for (u32 i = 0; i < 1024; i++) usb_wr32(hc->dma + i * 4, anchor | 2u);
    u32 qh = hc->dma + EHCI_QH_CTL, bq = hc->dma + EHCI_QH_BULK;
    usb_wr32(qh, bq | 2u);                                           /* the async ring: control QH (the head, H = 1) -> bulk QH -> back to the control QH */
    usb_wr32(qh + 4, (1u << 15) | (2u << 12));
    usb_wr32(qh + 16, 1); usb_wr32(qh + 20, 1);
    usb_wr32(bq, qh | 2u);
    usb_wr32(bq + 4, (2u << 12) | (1u << 14));                       /* high speed, qTD-supplied toggle; address and endpoint are filled in per transfer */
    usb_wr32(bq + 8, 1u << 30);
    usb_wr32(bq + 16, 1); usb_wr32(bq + 20, 1);                      /* idle: no next qTD */

    if (hcc & 1u) usb_wr32(e->op + 0x10, 0);                         /* 4 GB segment 0 */
    usb_wr32(e->op + 8, 0);                                          /* no interrupts */
    usb_wr32(e->op + 0x14, hc->dma);                                 /* PERIODICLISTBASE */
    usb_wr32(e->op + 0x18, qh);                                      /* ASYNCLISTADDR */
    usb_wr32(e->op + 4, 0x3Fu);                                      /* clear stale status */
    usb_wr32(e->op, (8u << 16) | (1u << 4) | 1u);                    /* Run, periodic schedule on, 1 ms interrupt threshold */
    if (!ehci_wait(e->op + 4, 1u << 12, 0, 500)) { usb_log("EHCI: would not start"); return 0; }
    usb_wr32(e->op + 0x40, 1u);                                      /* CONFIGFLAG: route all ports to us */
    for (int p = 0; p < hc->nports; p++) {
        u32 pa = e->op + 0x44u + 4u * (u32)p, ps = usb_rd32(pa);
        if (!(ps & (1u << 12))) usb_wr32(pa, ps | (1u << 12));
    }
    delay_ms(100);
    return 1;
}

/* see xhci_port_scan: 0 nothing, 1 a high-speed device is ready, 2 it left. Anything slower is handed to the companion. */
int ehci_port_scan(usb_hc_t *hc, int port, int first, int *speed) {
    ehci_t *e = &ehci_st[hc->idx];
    u32 pa = e->op + 0x44u + 4u * (u32)port, ps = usb_rd32(pa);
    u32 csc = ps & 2u;
    if (csc) usb_wr32(pa, ps);                                       /* write-1-to-clear on the change bits, the rest rewritten as read */
    if (!csc && !first) return 0;
    if (ps & (1u << 13)) return 0;                                   /* the companion owns this port */
    if (!(ps & 1u)) return csc ? 2 : 0;
    if (((ps >> 10) & 3u) == 1u) {                                   /* K state: a low-speed device -- not ours */
        usb_wr32(pa, usb_rd32(pa) | (1u << 13));
        usb_log("EHCI: low-speed device handed to the companion controller");
        return 0;
    }
    usb_wr32(pa, (usb_rd32(pa) & ~4u) | (1u << 8));                  /* port reset */
    delay_ms(50);
    usb_wr32(pa, usb_rd32(pa) & ~(1u << 8));
    for (int i = 0; i < 20 && (usb_rd32(pa) & (1u << 8)); i++) delay_ms(1);
    delay_ms(10);
    ps = usb_rd32(pa);
    if (!(ps & 4u)) {                                                /* not enabled after reset: not high speed */
        usb_wr32(pa, ps | (1u << 13));
        usb_log("EHCI: full-speed device handed to the companion controller");
        return 0;
    }
    *speed = USB_SPEED_HIGH;
    return 1;
}

int ehci_address(usb_hc_t *hc, usb_dev_t *d) {
    (void)hc;
    d->mps0 = 64;
    return 1;                                                        /* SET_ADDRESS itself is core.h's job (it needs control()) */
}

/* One control transfer. `addr` is the device's USB address (0 while it is still being addressed). */
int ehci_control(usb_hc_t *hc, usb_dev_t *d, const u8 *setup, u16 len, int in) {
    ehci_t *e = &ehci_st[hc->idx];
    u32 qh = hc->dma + EHCI_QH_CTL, q0 = hc->dma + EHCI_QTD_CTL, q1 = q0 + 32, q2 = q1 + 32, sb = hc->dma + EHCI_SETUP_BUF;
    u32 cmd = usb_rd32(e->op);
    if (cmd & (1u << 5)) { usb_wr32(e->op, cmd & ~(1u << 5)); ehci_wait(e->op + 4, 1u << 15, 0, 100); }
    for (int i = 0; i < 8; i++) *(volatile u8 *)(sb + (u32)i) = setup[i];
    ehci_zero_qtd(q0); ehci_zero_qtd(q1); ehci_zero_qtd(q2);
    usb_wr32(q0 + 8, (2u << 8) | (3u << 10) | (8u << 16) | 0x80u);
    usb_wr32(q0 + 12, sb);
    u32 last = q0;
    if (len) {
        usb_wr32(q0, q1);
        usb_wr32(q1 + 8, (1u << 31) | ((in ? 1u : 0u) << 8) | (3u << 10) | ((u32)len << 16) | 0x80u);
        usb_wr32(q1 + 12, (u32)usb_cbuf);
        usb_wr32(q1, q2);
    } else usb_wr32(q0, q2);
    usb_wr32(q2 + 8, (1u << 31) | (((in && len) ? 0u : 1u) << 8) | (3u << 10) | (1u << 15) | 0x80u);
    last = q2;
    usb_wr32(qh + 4, (u32)d->addr | (2u << 12) | (1u << 14) | (1u << 15) | ((u32)d->mps0 << 16));
    usb_wr32(qh + 8, 1u << 30);
    usb_wr32(qh + 12, 0); usb_wr32(qh + 20, 1); usb_wr32(qh + 24, 0);
    usb_wr32(qh + 16, q0);                                           /* next qTD: this arms the QH */
    usb_wr32(e->op + 0x18, qh);
    usb_wr32(e->op, usb_rd32(e->op) | (1u << 5));
    int res = -1;
    for (int i = 0; i < 1000; i++) {
        u32 t0 = usb_rd32(q0 + 8), t1 = len ? usb_rd32(q1 + 8) : 0, t2 = usb_rd32(last + 8);
        if ((t0 | t1 | t2) & 0x78u) break;                           /* halted / buffer / babble / transaction error */
        if (!(t2 & 0x80u)) {
            res = len ? (int)(len - ((t1 >> 16) & 0x7FFFu)) : 0;
            break;
        }
        delay_ms(1);
    }
    cmd = usb_rd32(e->op);
    usb_wr32(e->op, cmd & ~(1u << 5));
    ehci_wait(e->op + 4, 1u << 15, 0, 100);
    return res;
}

int ehci_setup_intr(usb_hc_t *hc, usb_dev_t *d) {
    ehci_t *e = &ehci_st[hc->idx];
    int n = -1;
    for (int i = 0; i < EHCI_MAX_INT; i++) if (!e->used[i]) { n = i; break; }
    if (n < 0) return 0;
    e->used[n] = 1; e->dt[n] = 0; d->slot = (u8)n;
    u32 base = hc->dma + EHCI_INT_BASE + 0x100u * (u32)n, qh = base, q = base + 0x40, rb = base + 0x80;
    usb_zero((void *)base, 0x100);
    usb_wr32(q, 1); usb_wr32(q + 4, 1);
    usb_wr32(q + 8, (1u << 8) | (3u << 10) | (1u << 15) | ((u32)d->rlen << 16) | 0x80u);
    usb_wr32(q + 12, rb);
    usb_wr32(qh + 4, (u32)d->addr | ((u32)d->ep << 8) | (2u << 12) | ((u32)d->ep_mps << 16));
    usb_wr32(qh + 8, (1u << 30) | 1u);                               /* one transaction, in micro-frame 0 */
    usb_wr32(qh + 20, 1);
    usb_wr32(qh + 16, q);
    u32 anchor = hc->dma + EHCI_ANCHOR;
    usb_wr32(qh, usb_rd32(anchor));                                  /* link it in right behind the anchor */
    USB_BARRIER();
    usb_wr32(anchor, qh | 2u);
    return 1;
}

int ehci_intr_poll(usb_hc_t *hc, usb_dev_t *d, u8 *buf) {
    ehci_t *e = &ehci_st[hc->idx];
    u32 n = d->slot;
    u32 base = hc->dma + EHCI_INT_BASE + 0x100u * n, qh = base, q = base + 0x40, rb = base + 0x80;
    u32 tok = usb_rd32(q + 8);
    if (tok & 0x80u) return -1;                                      /* still waiting for the device */
    if (tok & 0x78u) { d->dead = 1; return -1; }
    u32 left = (tok >> 16) & 0x7FFFu;
    u32 got = d->rlen > left ? d->rlen - left : 0;
    for (u32 i = 0; i < got && i < 64; i++) buf[i] = *(volatile u8 *)(rb + i);
    e->dt[n] ^= 1;
    usb_wr32(q, 1); usb_wr32(q + 4, 1);
    usb_wr32(q + 12, rb);                                            /* the controller moves the buffer pointer as it fills it: a re-armed qTD must be rebuilt whole */
    for (u32 k = 16; k < 32; k += 4) usb_wr32(q + k, 0);
    usb_wr32(q + 8, ((u32)e->dt[n] << 31) | (1u << 8) | (3u << 10) | (1u << 15) | ((u32)d->rlen << 16) | 0x80u);
    usb_wr32(qh + 24, 0);
    usb_wr32(qh + 20, 1);
    USB_BARRIER();
    usb_wr32(qh + 16, q);
    return (int)got;
}

void ehci_release(usb_hc_t *hc, usb_dev_t *d) {
    ehci_t *e = &ehci_st[hc->idx];
    u32 qh = hc->dma + EHCI_INT_BASE + 0x100u * (u32)d->slot;
    usb_wr32(qh + 16, 1); usb_wr32(qh + 24, 0x40u);
    e->used[d->slot] = 0;
}


/* ---- mass storage: bulk transfers (usb.h's usb_bulk() for a device on this controller) ---- */

int ehci_setup_bulk(usb_hc_t *hc, usb_dev_t *d) {
    (void)hc;
    if (d->bin < 1 || d->bin > 15 || d->bout < 1 || d->bout > 15 || d->bmps < 8 || d->bmps > 512) return 0;
    d->dt_in = 0; d->dt_out = 0;
    return 1;
}

u32 ehci_bulk_packets(u32 got, u32 len, u32 mps, int in) {
    if (!mps) return 0;
    if (len == 0) return 1;                                          /* a zero-length transfer is one zero-length packet */
    u32 p = (got + mps - 1u) / mps;
    if (in && got < len && got % mps == 0) p++;                      /* ended early on a full packet: the zero-length packet that ended it */
    return p;
}

/* Stop the asynchronous schedule (the controller may be writing into a buffer that is about to be reused) and make the bulk QH idle. */
static void ehci_bulk_idle(ehci_t *e, u32 qh) {
    u32 cmd = usb_rd32(e->op);
    if (cmd & (1u << 5)) { usb_wr32(e->op, cmd & ~(1u << 5)); ehci_wait(e->op + 4, 1u << 15, 0, 100); }
    usb_wr32(qh + 12, 0); usb_wr32(qh + 16, 1); usb_wr32(qh + 20, 1); usb_wr32(qh + 24, 0);
}

void ehci_clear_halt(usb_hc_t *hc, usb_dev_t *d, int in) {
    if (in) d->dt_in = 0; else d->dt_out = 0;                        /* CLEAR_FEATURE(ENDPOINT_HALT) (sent by core.c) resets the device's toggle too */
    ehci_bulk_idle(&ehci_st[hc->idx], hc->dma + EHCI_QH_BULK);
}

int ehci_bulk(usb_hc_t *hc, usb_dev_t *d, int in, void *buf, u32 len) {
    ehci_t *e = &ehci_st[hc->idx];
    u32 mps = d->bmps;
    if (!mps || len > EHCI_BULK_MAX) return -1;
    u32 qh = hc->dma + EHCI_QH_BULK, q = hc->dma + EHCI_QTD_BULK;
    u32 a = (u32)(unsigned long)buf;
    u8 *dtp = in ? &d->dt_in : &d->dt_out;

    /* 1. the qTD: active, PID, three error tries, interrupt on completion, the byte count and the data toggle. Its five buffer pointers name the
     *    five pages from the one the buffer starts in (the first one also carries the offset): the controller steps from page to page by itself. */
    ehci_zero_qtd(q);
    usb_wr32(q + 8, 0x80u | ((in ? 1u : 0u) << 8) | (3u << 10) | (1u << 15) | (len << 16) | ((u32)(*dtp & 1u) << 31));
    usb_wr32(q + 12, a);
    for (u32 k = 1; k < 5; k++) usb_wr32(q + 12 + 4u * k, (a & ~0xFFFu) + 0x1000u * k);

    /* 2. the QH, while it is idle (its overlay has no active qTD and no next one), then the qTD pointer that arms it */
    usb_wr32(qh + 4, (u32)d->addr | ((u32)(in ? d->bin : d->bout) << 8) | (2u << 12) | (1u << 14) | (mps << 16));
    usb_wr32(qh + 8, 1u << 30);
    usb_wr32(qh + 12, 0); usb_wr32(qh + 20, 1); usb_wr32(qh + 24, 0);
    for (u32 k = 28; k < 48; k += 4) usb_wr32(qh + k, 0);
    USB_BARRIER();
    usb_wr32(qh + 16, q);
    u32 cmd = usb_rd32(e->op);
    if (!(cmd & (1u << 5))) {                                        /* the schedule is off (first transfer, or a control transfer stopped it) */
        usb_wr32(e->op + 0x18, hc->dma + EHCI_QH_CTL);               /* it starts where this register says: at the head of the ring */
        usb_wr32(e->op, cmd | (1u << 5));
    }

    /* 3. wait: the first moments are spun (a flash drive answers in microseconds), then 1 ms steps, about 4 s in all */
    for (int i = 0; i < 4000; i++) {
        u32 t = usb_rd32(q + 8);
        if (!(t & 0x80u)) {                                          /* no longer active: done, stalled or failed */
            if (t & 0x78u) { ehci_bulk_idle(e, qh); return (t & 0x38u) ? -1 : -2; }   /* halted alone is a STALL; with the buffer / babble / transaction bits an error */
            u32 got = len - (((t >> 16) & 0x7FFFu) < len ? ((t >> 16) & 0x7FFFu) : len);   /* a short packet leaves bytes untransferred */
            *dtp = (u8)((*dtp ^ ehci_bulk_packets(got, len, mps, in)) & 1u);
            return (int)got;
        }
        if (i > 50) delay_ms(1);
    }
    ehci_bulk_idle(e, qh);                                           /* a timeout: nothing may be left running into the buffer */
    return -1;
}
