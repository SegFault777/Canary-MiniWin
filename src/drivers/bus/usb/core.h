/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef USB_CORE_H
#define USB_CORE_H
#include "kernel/types.h"
#include "drivers/bus/usb/usb.h"
#include "drivers/bus/usb/xhci.h"
#include "drivers/bus/usb/ehci.h"
#include "drivers/bus/usb/ohci.h"
#include "drivers/bus/usb/hid.h"

/* usb/core.h -- what ties the three host controller drivers and the HID class driver together: finding the controllers on
 * the PCI bus, enumerating every device that shows up on a root port (address, descriptors, configuration), picking the HID
 * function out of its configuration, and the one poll the main loop calls to move reports along and notice hot-plugging.
 *
 * Not implemented, and said so on purpose: external hubs (a device behind a hub is invisible), mass storage, and anything
 * that is not HID. UHCI controllers (the Intel companion kind) are listed in the log but not driven. */

extern const char *const usb_hc_names[4];

/* the interface candidates found while walking a configuration descriptor */
typedef struct { u8 num, sub, proto, ep, interval; u16 mps, rdesc_len; } usb_cand_t;

void usb_init(void);

void usb_poll(void);
#endif
