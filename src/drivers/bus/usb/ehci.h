/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef USB_EHCI_H
#define USB_EHCI_H
#include "drivers/bus/pci/pci.h"
#include "kernel/types.h"
#include "drivers/bus/usb/usb.h"

/* usb/ehci.h -- the EHCI (USB 2.0) host controller driver: PCI class 0C:03, prog-if 0x20.
 *
 * An EHCI controller only speaks HIGH speed. Every low- and full-speed device (which is to say nearly every keyboard and
 * mouse that exists) is handed to the controller's COMPANION (OHCI or UHCI) by setting the port-owner bit -- the
 * companion then sees an ordinary connect. So this driver's real jobs are: take the controller over from the BIOS, reset
 * it, route the ports to it (CONFIGFLAG), give away what is not high speed, and run the high-speed devices that remain
 * (virtual tablets, and the odd real HID gadget). On a machine whose companions are UHCI -- which this kernel does not
 * drive -- low/full-speed devices behind EHCI therefore stay dark; that is logged.
 *
 * The 64 KB DMA slice, offsets from its start:
 *      0x0000 periodic frame list (1024 entries, 4 KB)          0x1000 control QH (a one-QH asynchronous ring)
 *      0x1040 three control qTDs (setup, data, status)          0x10E0 the 8 setup bytes
 *      0x1100 periodic anchor QH (every frame-list entry points at it; interrupt QHs hang off it)
 *      0x2000 + 0x100 * n   interrupt device n (0..3): QH +0x00, qTD +0x40, report buffer +0x80
 *      0x3000 the bulk QH (mass storage; linked into the same asynchronous ring, behind the control QH)
 *      0x3040 the bulk qTD (one per transfer: a qTD reaches 5 pages, see EHCI_BULK_MAX)
 * A control transfer stops the asynchronous schedule, builds its three qTDs, starts it again and polls the last qTD: slow
 * in principle, simple and race-free in practice, and it only runs while enumerating.
 *
 * Bulk transfers (mass storage, 1.1-alpha-15-j) go through ONE shared bulk QH that stays in the asynchronous ring for good, so a transfer is
 * "rewrite the idle QH, hang the qTDs on it, wait for them" with no stopping and restarting of the schedule (the schedule is switched on at
 * the first transfer and left running; the control transfer above still stops it, and the next bulk transfer starts it again). Everything
 * is polled, one transfer at a time. The data toggle is not left to the QH (DTC = 1: every qTD carries its own), so ONE QH can serve every
 * endpoint; the toggles live in usb_dev_t.dt_in / dt_out and are advanced by counting the packets that really moved (ehci_bulk_packets()). */

#define EHCI_MAX_INT 4

typedef struct {
    u32 op;
    u8  used[EHCI_MAX_INT];
    u8  dt[EHCI_MAX_INT];
} ehci_t;

#define EHCI_QH_CTL     0x1000u
#define EHCI_QTD_CTL    0x1040u
#define EHCI_SETUP_BUF  0x10E0u
#define EHCI_ANCHOR     0x1100u
#define EHCI_INT_BASE   0x2000u
#define EHCI_QH_BULK    0x3000u
#define EHCI_QTD_BULK   0x3040u
#define EHCI_BULK_MAX   16384u           /* a qTD reaches 5 pages from wherever its buffer starts: at least 0x5000 - 0xFFF = 16385 bytes. So ONE qTD carries any buffer up to this size, aligned or not; longer is refused */
typedef char ehci_assert_one_qtd_is_enough[(0x5000u - 0xFFFu >= EHCI_BULK_MAX) ? 1 : -1];

int ehci_init(usb_hc_t *hc, pci_device_t *pd);

/* see xhci_port_scan: 0 nothing, 1 a high-speed device is ready, 2 it left. Anything slower is handed to the companion. */
int ehci_port_scan(usb_hc_t *hc, int port, int first, int *speed);

int ehci_address(usb_hc_t *hc, usb_dev_t *d);

/* One control transfer. `addr` is the device's USB address (0 while it is still being addressed). */
int ehci_control(usb_hc_t *hc, usb_dev_t *d, const u8 *setup, u16 len, int in);

int ehci_setup_intr(usb_hc_t *hc, usb_dev_t *d);

int ehci_intr_poll(usb_hc_t *hc, usb_dev_t *d, u8 *buf);

void ehci_release(usb_hc_t *hc, usb_dev_t *d);

/* Mass storage. ehci_setup_bulk() checks the endpoints and starts both data toggles at 0 (there is nothing to configure in the controller:
 * the bulk QH is rewritten for every transfer). ehci_bulk() is usb_bulk() for an EHCI device: bytes moved, -1 on an error or a timeout (the
 * schedule is stopped and the QH made idle, so nothing is left running into the buffer), -2 when the endpoint stalled. */
int  ehci_setup_bulk(usb_hc_t *hc, usb_dev_t *d);
int  ehci_bulk(usb_hc_t *hc, usb_dev_t *d, int in, void *buf, u32 len);
/* After a stall (and after the Bulk-Only reset): the toggle of that direction goes back to DATA0, as it does in the device, and the QH is made idle. */
void ehci_clear_halt(usb_hc_t *hc, usb_dev_t *d, int in);

/* How many packets crossed the bus when `got` of the `len` requested bytes moved over an endpoint whose packets are `mps` bytes (this decides the
 * next data toggle, see above). OUT: the packets the host sent. IN: a transfer that ended early on a packet of exactly `mps * k` bytes was
 * ended by a zero-length packet, which is one more packet and flips the toggle. A zero-length transfer is one (zero-length) packet. */
u32  ehci_bulk_packets(u32 got, u32 len, u32 mps, int in);
#endif
