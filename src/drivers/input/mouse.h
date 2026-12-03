/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MOUSE_H
#define MOUSE_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"

/* mouse.h -- the mouse: initialises the auxiliary device of the i8042 controller and decodes its 3-byte packets into movement
 * and button state, by polling. A USB mouse or tablet (usb/hid.h) reports through mouse_usb_report()/mouse_usb_abs() below
 * and shows up in the very same mouse_dx/dy/left/click_event variables, so the desktop code has one mouse to think about. */

#define PS2_DATA    0x60
#define PS2_STATUS  0x64
#define PS2_CMD     0x64

static inline void ps2_wait_input_clear(void) {
    /* Spin until the controller says "yeah okay, go ahead and write."
     * The timeout exists so we don't sit here forever like an idiot if
     * the hardware never answers. */
    int timeout = 100000;
    while ((inb(PS2_STATUS) & 0x02) && timeout--) { }
}

static inline void ps2_wait_output_full(void) {
    /* Same deal but for reading: wait for the controller to actually
     * have something for us before we go grabbing garbage off the bus. */
    int timeout = 100000;
    while (!(inb(PS2_STATUS) & 0x01) && timeout--) { }
}

static inline void ps2_write_cmd(u8 cmd) {
    ps2_wait_input_clear();
    outb(PS2_CMD, cmd);
}

static inline void ps2_write_data(u8 data) {
    ps2_wait_input_clear();
    outb(PS2_DATA, data);
}

static inline u8 ps2_read_data(void) {
    ps2_wait_output_full();
    return inb(PS2_DATA);
}

/* Yell a byte at the mouse (PS/2 port 2) and wait for it to grunt back an
 * ACK. If it doesn't, that's a problem for future us. */
static inline void mouse_write(u8 val) {
    ps2_write_cmd(0xD4);       /* "oi, next byte's for the mouse" */
    ps2_write_data(val);
    (void)ps2_read_data();    /* the grunt */
}

extern int mouse_dx;
extern int mouse_dy;

/* POINTER SPEED (Settings > Mouse): 0 = slow (x1/2), 1 = normal, 2 = fast (x2), 3 = faster (x3). Relative motion is scaled by
 * num/den with the remainder carried to the next report, so "slow" still moves on a 1-count nudge every second time instead of
 * never. (Tablets report absolute positions and are not scaled.) */
extern int mouse_speed;

static inline int mouse_scale(int d, int *rem) {
    static const signed char num[4] = { 1, 1, 2, 3 }, den[4] = { 2, 1, 1, 1 };
    int n = num[mouse_speed & 3], m = den[mouse_speed & 3];
    int a = *rem + d * n, out = a / m;
    *rem = a - out * m;
    return out;
}
extern int mouse_left_handed;
extern int mouse_left;
extern int mouse_right;

extern int mouse_click_event;
extern int mouse_release_event;

extern int mouse_rclick_event;

/* What the USB HID driver leaves here between two mouse_poll() calls. Relative mice add into the dx/dy accumulators; a
 * tablet (an absolute pointer, the kind VirtualBox and VMware present by default) sets a target position instead. */
extern int mouse_usb_dx;
extern int mouse_usb_dy;
extern int mouse_usb_left;
extern int mouse_usb_right;

extern int mouse_usb_pending;
extern int mouse_wheel;
extern int mouse_packet_len;
static inline void mouse_wheel_add(int n) { mouse_wheel += n; }
extern int mouse_abs_x;
extern int mouse_abs_y;
extern int mouse_abs_valid;
static inline void mouse_usb_report(int dx, int dy, int left, int right) {
    mouse_usb_dx += dx; mouse_usb_dy += dy;
    mouse_usb_left = left; mouse_usb_right = right;
    mouse_usb_pending = 1;
}
static inline void mouse_usb_abs(int x, int y, int left, int right) {
    mouse_abs_x = x; mouse_abs_y = y; mouse_abs_valid = 1;
    mouse_usb_left = left; mouse_usb_right = right;
    mouse_usb_pending = 1;
}

void mouse_init(void);

/* Call this every loop iteration, no exceptions. Hoovers up every mouse
 * byte currently sitting in the PS/2 buffer, glues them into 3-byte
 * packets, and updates dx/dy/buttons once a full packet's in hand. We
 * drain the WHOLE queue in one go instead of one byte at a time --
 * learned that one the hard way, see the framing comment below for the
 * gory details of how badly that went the first time.
 * Returns 1 if we actually got at least one full packet, 0 if the mouse
 * had nothing to say for itself. */
int mouse_poll(void);

#endif
