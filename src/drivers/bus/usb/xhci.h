/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef USB_XHCI_H
#define USB_XHCI_H
#include "drivers/bus/pci/pci.h"
#include "kernel/types.h"
#include "drivers/bus/usb/usb.h"

/* usb/xhci.h -- the xHCI (USB 3.x) host controller driver: PCI class 0C:03, prog-if 0x30. The one every modern machine and
 * hypervisor has (QEMU qemu-xhci, VirtualBox "USB 3.0", VMware "USB 3.1"). It drives USB 1.1/2.0/3.x devices through the
 * same ports, so unlike EHCI there is no companion controller to hand anything to.
 *
 * What it does: reset and run the controller, take it over from the BIOS, hand it a command ring and an event ring, then
 * per device: Enable Slot, Address Device (which also performs SET_ADDRESS), control transfers on endpoint 0, Configure
 * Endpoint for the one interrupt-IN endpoint HID needs, and a Normal TRB that is re-armed every time it completes.
 * Everything is polled: the event ring is simply read again whenever somebody wants to know.
 *
 * The 64 KB DMA slice (MW_USB_DMA_ADDR + n * MW_USB_HC_STRIDE), all offsets from its start:
 *      0x0000 DCBAA (9 entries)   0x0100 scratchpad pointer array   0x0200 command ring (64 TRBs)
 *      0x0600 event ring (64 TRBs)   0x0A00 event ring segment table
 *      0x1000 * slot (slot 1..6): +0x000 output context, +0x600 input context, +0xC00 EP0 ring (16 TRBs),
 *                                 +0xD00 interrupt ring (16 TRBs), +0xE00 report buffer
 *                                 (a mass storage device uses +0xD00 for its bulk OUT ring and +0xE00 for its bulk IN ring: 16 TRBs each)
 *      0x8000 scratchpad pages (up to 8 x 4 KB -- plenty for QEMU and the controllers we know; more fails the init, loudly) */

#define XHCI_MAX_SLOTS   6
#define XHCI_EP0_N       16
#define XHCI_INT_N       16

typedef struct { u32 base; u8 n, enq, cyc; } xhci_ring_t;

typedef struct {
    u32 op, rt, db;                   /* operational / runtime / doorbell register blocks */
    u8  cs;                           /* context size in bytes: 32, or 64 when HCCPARAMS1.CSZ is set */
    u8  maxslots;
    xhci_ring_t cmd;
    u32 ev_base; u8 ev_deq, ev_cyc;
    volatile u8 cmd_done, cmd_code, cmd_slot;
    xhci_ring_t ep0[XHCI_MAX_SLOTS + 1], intr[XHCI_MAX_SLOTS + 1];
    volatile u8 ep0_done[XHCI_MAX_SLOTS + 1], ep0_code[XHCI_MAX_SLOTS + 1];
    volatile u8 xf_done[XHCI_MAX_SLOTS + 1], xf_code[XHCI_MAX_SLOTS + 1];
    u32 xf_resid[XHCI_MAX_SLOTS + 1];
    u8  dci[XHCI_MAX_SLOTS + 1];
    xhci_ring_t bo[XHCI_MAX_SLOTS + 1], bi[XHCI_MAX_SLOTS + 1];     /* mass storage: the bulk OUT and bulk IN transfer rings of a slot */
    u8  dci_o[XHCI_MAX_SLOTS + 1], dci_i[XHCI_MAX_SLOTS + 1];
} xhci_t;

static inline u32 xhci_slot_base(usb_hc_t *hc, int slot) { return hc->dma + 0x1000u * (u32)slot; }

/* ---- events ---- */
void xhci_events(usb_hc_t *hc);

int xhci_init(usb_hc_t *hc, pci_device_t *pd);

/* One port's state change, for core.h: 0 = nothing new, 1 = a device is connected and the port is enabled (*speed set),
 * 2 = a device went away. `first` treats an already-connected port as new. */
int xhci_port_scan(usb_hc_t *hc, int port, int first, int *speed);

/* ---- per device ---- */
int xhci_address(usb_hc_t *hc, usb_dev_t *d);

void xhci_set_mps0(usb_hc_t *hc, usb_dev_t *d, u32 mps);

/* Control transfer on EP0: returns bytes moved in the data stage (0 for none), or -1. */
int xhci_control(usb_hc_t *hc, usb_dev_t *d, const u8 *setup, u16 len, int in);

int xhci_setup_intr(usb_hc_t *hc, usb_dev_t *d);

/* After core.h has run xhci_events(): did the interrupt transfer finish? Copies the report to `buf` and re-arms. */
int xhci_intr_poll(usb_hc_t *hc, usb_dev_t *d, u8 *buf);

void xhci_release(usb_hc_t *hc, usb_dev_t *d);
/* mass storage (msc.h): Configure Endpoint for the two bulk endpoints, one bulk transfer, and the recovery from a stall */
int  xhci_setup_bulk(usb_hc_t *hc, usb_dev_t *d);
int  xhci_bulk(usb_hc_t *hc, usb_dev_t *d, int in, void *buf, u32 len);
void xhci_clear_halt(usb_hc_t *hc, usb_dev_t *d, int in);
#endif
