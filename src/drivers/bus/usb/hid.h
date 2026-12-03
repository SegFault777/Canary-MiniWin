/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef USB_HID_H
#define USB_HID_H
#include "kernel/types.h"
#include "drivers/bus/usb/usb.h"

/* usb/hid.h -- the USB Human Interface Device class: turns the reports a keyboard, mouse or tablet sends into the same
 * key codes and pointer state the PS/2 drivers produce (keyboard_inject(), mouse_usb_report()/mouse_usb_abs()).
 *
 * Keyboards run in BOOT PROTOCOL: an 8-byte report (modifier bits, a reserved byte, up to six key usages) that every
 * keyboard supports, so no report descriptor is needed. A usage is turned into a PS/2 set-1 scancode and looked up in the
 * very same tables keyboard.h uses, which makes a USB 'A' and a PS/2 'A' the same byte by construction (Shift, Ctrl and
 * Right Alt included). USB sends no key repeat, so the driver repeats the last key itself: 500 ms delay, then every 40 ms.
 *
 * Mice run in boot protocol when they offer it (3 bytes: buttons, dx, dy). Everything else that points -- notably the
 * absolute "USB tablet" VirtualBox and QEMU present by default, which has no boot mode -- goes through a small HID report
 * descriptor parser that finds the button bits and the X/Y fields; relative fields move the pointer, absolute ones are
 * scaled to the screen. */

void hid_kbd_tick(usb_dev_t *d, u32 now);

void hid_report(usb_dev_t *d, const u8 *r, int n);

/* The fixed layouts of the boot protocol */
void hid_boot_mouse_layout(usb_dev_t *d);

/* A compact HID report descriptor walk: finds the first run of buttons and the X and Y fields of ONE report (the report id
 * of the first thing that matches), and says whether the pointer is relative or absolute. Returns HID_MOUSE, HID_TABLET or
 * HID_NONE. It understands exactly the items that matter -- usage page, usages and usage ranges, logical min/max, report
 * size/count/id, and Input -- and skips everything else, which is what makes it small. */
int hid_parse_report_desc(usb_dev_t *d, const u8 *p, int len);
#endif
