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
 * A control transfer stops the asynchronous schedule, builds its three qTDs, starts it again and polls the last qTD: slow
 * in principle, simple and race-free in practice, and it only runs while enumerating. */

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

int ehci_init(usb_hc_t *hc, pci_device_t *pd);

/* see xhci_port_scan: 0 nothing, 1 a high-speed device is ready, 2 it left. Anything slower is handed to the companion. */
int ehci_port_scan(usb_hc_t *hc, int port, int first, int *speed);

int ehci_address(usb_hc_t *hc, usb_dev_t *d);

/* One control transfer. `addr` is the device's USB address (0 while it is still being addressed). */
int ehci_control(usb_hc_t *hc, usb_dev_t *d, const u8 *setup, u16 len, int in);

int ehci_setup_intr(usb_hc_t *hc, usb_dev_t *d);

int ehci_intr_poll(usb_hc_t *hc, usb_dev_t *d, u8 *buf);

void ehci_release(usb_hc_t *hc, usb_dev_t *d);
#endif
