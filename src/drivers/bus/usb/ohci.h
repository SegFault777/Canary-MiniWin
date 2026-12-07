/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef USB_OHCI_H
#define USB_OHCI_H
#include "drivers/bus/pci/pci.h"
#include "kernel/types.h"
#include "drivers/bus/usb/usb.h"

/* usb/ohci.h -- the OHCI (USB 1.1) host controller driver: PCI class 0C:03, prog-if 0x10. VirtualBox's "USB 1.1" controller,
 * QEMU's pci-ohci, the AMD/NEC/Apple chipsets' real ones -- and the COMPANION that EHCI hands every low- and full-speed
 * device to, which is why this driver is the one that actually finds most real keyboards and mice.
 *
 * OHCI is built from endpoint descriptors (ED) pointing at chains of transfer descriptors (TD). A control transfer builds
 * setup/data/status TDs behind one ED on the control list, starts the list and waits for the ED's head pointer to reach
 * its tail; an interrupt endpoint is an ED hung in every slot of the periodic table (HCCA) whose tail TD is renewed after
 * each completion. The controller turns finished TDs into a "done queue" it announces by interrupt; we do not use
 * interrupts, but the controller will not report further completions until that announcement is acknowledged, so
 * ohci_events() does exactly that.
 *
 * The 64 KB DMA slice, offsets from its start:
 *      0x0000 HCCA (256 bytes, 256-aligned)    0x0100 control ED    0x0120 four control TDs (setup, data, status, tail)
 *      0x0160 the 8 setup bytes                0x0170 periodic anchor ED (K bit set: always skipped)
 *      0x0180 the bulk ED                      0x0190 the bulk data TD        0x01A0 the bulk dummy tail TD
 *      0x0200 + 0x100 * n   interrupt device n (0..3): ED +0x00, TD A +0x10, TD B +0x20, report buffer +0x40
 *
 * Bulk transfers (mass storage, 1.1-alpha-15-k): ONE bulk ED, linked into the controller's bulk list for good (HcBulkHeadED, set when the first drive is
 * set up). While nothing is queued the ED has its K bit set, so the controller walks past it; a transfer rewrites the (skipped) ED, hangs ONE data TD
 * in front of the dummy tail TD, clears K and sets BulkListFilled, then polls the ED's HeadP until it reaches the tail (done), or comes back with the
 * H bit (halted: the TD's condition code says why). A TD may point at a buffer that crosses at most ONE page boundary, and 4096 bytes starting anywhere
 * do exactly that, so a transfer is at most OHCI_BULK_MAX = 4096 bytes: one TD, never a chain (the mass storage layer moves at most 4096 at a time).
 * The data toggle is explicit in the TD (not the ED's carry bit), so ONE ED serves every endpoint; the toggles live in usb_dev_t.dt_in / dt_out and
 * are advanced by usb_bulk_packets() (usb.h). An IN TD is built with the buffer-rounding bit so that a short packet ends it without an error. */

#define OHCI_MAX_INT 4

typedef struct {
    u32 base;
    u8  used[OHCI_MAX_INT];
    u8  cur[OHCI_MAX_INT];           /* which of the device's two TDs is the live one (the other is the dummy tail) */
} ohci_t;

#define OHCI_HCCA     0x0000u
#define OHCI_CED      0x0100u
#define OHCI_CTD      0x0120u
#define OHCI_SETUP    0x0160u
#define OHCI_ANCHOR   0x0170u
#define OHCI_BED      0x0180u
#define OHCI_BTD      0x0190u
#define OHCI_BTAIL    0x01A0u
#define OHCI_INT_BASE 0x0200u
#define OHCI_BULK_MAX 4096u

int ohci_init(usb_hc_t *hc, pci_device_t *pd);

void ohci_events(usb_hc_t *hc);

int ohci_port_scan(usb_hc_t *hc, int port, int first, int *speed);

int ohci_address(usb_hc_t *hc, usb_dev_t *d);

int ohci_control(usb_hc_t *hc, usb_dev_t *d, const u8 *setup, u16 len, int in);

int ohci_setup_intr(usb_hc_t *hc, usb_dev_t *d);

int ohci_intr_poll(usb_hc_t *hc, usb_dev_t *d, u8 *buf);

void ohci_release(usb_hc_t *hc, usb_dev_t *d);

/* Mass storage. ohci_setup_bulk() checks the endpoints (full speed: packets of 8..64 bytes), starts both data toggles at 0 and switches the bulk list on.
 * ohci_bulk() is usb_bulk() for an OHCI device: bytes moved, -1 on an error, a timeout (about 4 s) or more than OHCI_BULK_MAX bytes, -2 when the
 * endpoint stalled. After a failure the ED is skipped for a frame and emptied, so nothing is left running into the buffer. ohci_clear_halt() puts the
 * toggle of that direction back to DATA0 (as CLEAR_FEATURE(ENDPOINT_HALT) does in the device) and empties the ED. */
int  ohci_setup_bulk(usb_hc_t *hc, usb_dev_t *d);
int  ohci_bulk(usb_hc_t *hc, usb_dev_t *d, int in, void *buf, u32 len);
void ohci_clear_halt(usb_hc_t *hc, usb_dev_t *d, int in);
#endif
