/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef USB_UHCI_H
#define USB_UHCI_H
#include "drivers/bus/pci/pci.h"
#include "kernel/types.h"
#include "drivers/bus/usb/usb.h"

/* usb/uhci.h -- the UHCI (USB 1.1, Intel) host controller driver (1.1-alpha-15-l): PCI class 0C:03, prog-if 0x00. VMware's "USB 1.1" controller, QEMU's
 * piix3-usb-uhci, the Intel and VIA chipsets' real ones -- and the COMPANION that EHCI hands low- and full-speed devices to on those chipsets. This driver
 * does keyboards, mice and tablets (control transfers and interrupt-IN endpoints); mass storage on UHCI is left to 1.1-alpha-16 (usb_bulk() says -1).
 *
 * UHCI is the "simple" controller: its registers are I/O ports (PCI BAR4, not memory), the hardware walks a FRAME LIST of 1024 link pointers, one per
 * millisecond, and each pointer leads to a chain of queue heads (QH) whose element pointer leads to transfer descriptors (TD). One TD is ONE transaction
 * (one packet, so at most the endpoint's max packet size), its data toggle is written into it by software, and the controller marks it done (Active
 * cleared) and moves the queue head's element pointer on to the TD's link, or leaves the queue stuck on a TD that failed.
 *
 * What this driver builds: every one of the 1024 frame list entries points at the same chain
 *      interrupt QH 0 -> interrupt QH 1 -> interrupt QH 2 -> interrupt QH 3 -> control QH -> end
 * so every frame the controller offers each interrupt endpoint one IN token (a device with nothing to say NAKs it; the TD stays active and the controller
 * tries again next frame -- polling every frame is more often than a keyboard asks for, and costs a few dozen bit times each), then runs one control
 * transfer. The queue heads are linked once, at init; an unused one has its element pointer terminated. A control transfer is built and submitted STAGE
 * BY STAGE (the SETUP TD, then the chain of DATA TDs, then the STATUS TD), each time by pointing the control QH's element at the first TD and polling
 * the TDs' own status bits -- never the QH's element pointer, whose behaviour after a short packet differs between controllers. A chain is linked
 * depth-first so the controller may run several of its TDs in one frame. An interrupt endpoint is one TD that is re-armed after each report (the data
 * toggle is counted in usb_dev_t.dt_in).
 *
 * The 64 KB DMA slice, offsets from its start:
 *      0x0000 the frame list (1024 * 4 bytes, 4 KB aligned: FRBASEADD wants it so)
 *      0x1000 the control QH      0x1010 reserved for the bulk QH (alpha-16)
 *      0x1100 the control TDs, 16 bytes each: [0] SETUP, [1 .. nd] DATA (one per packet), [nd + 1] STATUS     (UHCI_CTL_TDS = 40 of them: 256 bytes of data at 8 per packet is 32)
 *      0x1400 the 8 setup bytes
 *      0x2000 + 0x100 * n   interrupt device n (0..3): QH +0x00, TD +0x10, report buffer +0x40 */

#define UHCI_FL        0x0000u
#define UHCI_QH_CTL    0x1000u
#define UHCI_QH_BULK   0x1010u
#define UHCI_TD_CTL    0x1100u
#define UHCI_CTL_TDS   40
#define UHCI_SETUP     0x1400u
#define UHCI_INT_BASE  0x2000u
#define UHCI_MAX_INT   4

typedef struct {
    u32 base;                        /* the I/O port base (PCI BAR4) */
    u8  used[UHCI_MAX_INT];
} uhci_t;

int  uhci_init(usb_hc_t *hc, pci_device_t *pd);
int  uhci_port_scan(usb_hc_t *hc, int port, int first, int *speed);
int  uhci_address(usb_hc_t *hc, usb_dev_t *d);
int  uhci_control(usb_hc_t *hc, usb_dev_t *d, const u8 *setup, u16 len, int in);
int  uhci_setup_intr(usb_hc_t *hc, usb_dev_t *d);
int  uhci_intr_poll(usb_hc_t *hc, usb_dev_t *d, u8 *buf);
void uhci_release(usb_hc_t *hc, usb_dev_t *d);
#endif
