/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef KEYBOARD_H
#define KEYBOARD_H
#include "arch/i386/cpu/io.h"

/* keyboard.h -- the keyboard: PS/2 scancodes (set 1) read from the i8042 controller by polling, turned into ASCII bytes with
 * Shift and the extended keys (arrows, Right Alt) handled. USB keyboards (usb/hid.h) feed the SAME stream through
 * keyboard_inject(): everything above this file asks keyboard_poll_key() and neither knows nor cares which wire a key came down. */

#define KBD_DATA_PORT   0x60
#define KBD_STATUS_PORT 0x64

/* A few special keys (arrows, Right Alt) don't fit in one byte -- the
 * keyboard sends a 0xE0 "heads up, extended key incoming" byte first,
 * then the actual code. Two-byte gang. */
#define SC_EXT_PREFIX  0xE0
#define SC_UP          0x48
#define SC_DOWN        0x50
#define SC_LEFT        0x4B
#define SC_RIGHT       0x4D
#define SC_RALT        0x38
#define SC_HOME        0x47
#define SC_END         0x4F
#define SC_DEL         0x53

/* What keyboard_poll_key() hands back for keys that aren't plain ASCII */
#define KEY_NONE   0
#define KEY_UP     -1
#define KEY_DOWN   -2
#define KEY_LEFT   -3
#define KEY_RIGHT  -4
#define KEY_RALT   -6
#define KEY_HOME   -7
#define KEY_END    -8
#define KEY_DEL    -9

/* US QWERTY scancode set 1 -> ASCII (unshifted). Index straight into this
 * with the raw scancode, no lookup table nonsense. */
extern const char scancode_ascii[128];

/* Same table but shift's held down -- SHOUTING, symbols, the works. */
extern const char scancode_ascii_shift[128];

extern int shift_held;
extern int ctrl_held;

static inline int keyboard_ctrl_held(void) { return ctrl_held; }
static inline int keyboard_shift_held(void) { return shift_held; }

/* A small ring of keys that did not come from the i8042: the USB HID driver (usb/hid.h) pushes finished key codes here
 * (ASCII, or KEY_UP.. for the special ones) and sets shift_held/ctrl_held itself from the report's modifier byte. */
#define KBD_Q_SIZE 32
extern int kbd_q[KBD_Q_SIZE];
extern int kbd_q_head;
extern int kbd_q_tail;
static inline void keyboard_inject(int key) {
    int next = (kbd_q_tail + 1) % KBD_Q_SIZE;
    if (next == kbd_q_head) return;                 /* full: drop the key rather than the kernel */
    kbd_q[kbd_q_tail] = key;
    kbd_q_tail = next;
}

/* Returns:
 *   > 0   : an actual ASCII character, somebody pressed a real key
 *   KEY_UP/DOWN/LEFT/RIGHT/F7/RALT (negative) : a special key, no ASCII for you
 *   0     : nothing happened, or it was a release, or just a modifier --
 *           either way, move along
 * Non-blocking, call it every loop iteration and don't be shy about it. */
int keyboard_poll_key(void);

/* Old dumb wrapper from before arrow keys existed. Kept around because
 * something might still call it and I'm not in the mood to go hunting. */
static inline char keyboard_poll(void) {
    int k = keyboard_poll_key();
    if (k > 0) return (char)k;
    return 0;
}

#endif
