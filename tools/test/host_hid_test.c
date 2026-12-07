/* SPDX-License-Identifier: GPL-3.0-only */
/* host_hid_test.c -- the USB HID keyboard code (src/drivers/bus/usb/hid.c): key presses, releases, rollover and KEY REPEAT, against the clock the kernel really
 * uses. It exists because 1.1-alpha-15 turned the PIT into a 1 kHz scheduler tick (usb_now_ms() then returns mw_irq_ticks) while hid.c still started the repeat
 * timer from a variable that stopped moving: the first repeat fired at once and EVERY key was typed twice on every USB keyboard (found on QEMU's UHCI,
 * 1.1-alpha-15-l). tools/test/run_host_hid.sh builds it with ASan/UBSan and runs it. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "kernel/types.h"
#define IO_H
static inline void outb(u16 p, u8 v) { (void)p; (void)v; }
static inline u8   inb(u16 p) { (void)p; return 0; }
static inline void outw(u16 p, u16 v) { (void)p; (void)v; }
static inline u16  inw(u16 p) { (void)p; return 0; }
static inline void outl(u16 p, u32 v) { (void)p; (void)v; }
static inline u32  inl(u16 p) { (void)p; return 0; }
static inline void io_wait(void) {}

u32 pit_reload = 1193;                                    /* the PIT is the 1 kHz scheduler tick */
volatile u32 mw_irq_ticks;                                /* what usb_now_ms() returns then */
void delay_ms(u32 ms) { mw_irq_ticks += ms; }

const char scancode_ascii[128]       = { [0x32] = 'm', [0x11] = 'w', [0x14] = 't', [0x12] = 'e', [0x1F] = 's', [0x1E] = 'a' };
const char scancode_ascii_shift[128] = { [0x32] = 'M', [0x11] = 'W', [0x14] = 'T', [0x12] = 'E', [0x1F] = 'S', [0x1E] = 'A' };
int shift_held, ctrl_held;
int kbd_q[32]; int kbd_q_head, kbd_q_tail;
int mouse_wheel, vga_w = 640, vga_h = 480;
int mouse_usb_dx, mouse_usb_dy, mouse_usb_left, mouse_usb_right, mouse_usb_pending, mouse_abs_x, mouse_abs_y, mouse_abs_valid;      /* the mouse half of hid.c is linked but not exercised here */
#include "../../src/drivers/bus/usb/usb.c"
#include "../../src/drivers/bus/usb/hid.c"

static int checks, fails;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { fails++; printf("  FAIL  line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int pop(void) { if (kbd_q_head == kbd_q_tail) return 0; int k = kbd_q[kbd_q_head]; kbd_q_head = (kbd_q_head + 1) % 32; return k; }
static int pending(void) { return (kbd_q_tail - kbd_q_head + 32) % 32; }
static void at(u32 ms, usb_dev_t *d) { mw_irq_ticks = ms; hid_kbd_tick(d, usb_now_ms()); }

int main(void) {
    usb_dev_t d; memset(&d, 0, sizeof d); d.hid = HID_KBD;
    u8 up[8] = {0}, m_down[8] = {0, 0, 0x10, 0}, mw_down[8] = {0, 0, 0x10, 0x1A};     /* usage 0x10 = m, 0x1A = w */

    printf("a press is typed once, however late the clock is\n");
    mw_irq_ticks = 26000;                                  /* 26 s after boot: far above 500, where the bug put the repeat timer */
    hid_report(&d, m_down, 8);
    CHECK(pending() == 1 && pop() == 'm', "one 'm' for one press");
    at(26001, &d); at(26010, &d); at(26100, &d); at(26400, &d);
    CHECK(pending() == 0, "nothing repeats during the first 500 ms (%d pending)", pending());
    hid_report(&d, up, 8);
    at(26600, &d); at(27000, &d);
    CHECK(pending() == 0, "a key released before the delay never repeats");

    printf("a key that is held repeats after 500 ms, every 40 ms\n");
    mw_irq_ticks = 30000;
    hid_report(&d, m_down, 8); pop();
    at(30499, &d);
    CHECK(pending() == 0, "not yet at 499 ms");
    at(30500, &d);
    CHECK(pending() == 1 && pop() == 'm', "the first repeat at 500 ms");
    at(30520, &d);
    CHECK(pending() == 0, "none at 520 ms");
    at(30540, &d);
    CHECK(pending() == 1 && pop() == 'm', "the next at 540 ms");
    hid_report(&d, up, 8);
    at(30580, &d); at(31000, &d);
    CHECK(pending() == 0, "releasing the key stops the repeat");

    printf("two keys: the newer one repeats, the older one does not come back\n");
    mw_irq_ticks = 40000;
    hid_report(&d, m_down, 8); pop();
    mw_irq_ticks = 40100;
    hid_report(&d, mw_down, 8);
    CHECK(pending() == 1 && pop() == 'w', "only the new key is typed (held keys are not new presses)");
    at(40600, &d);
    CHECK(pending() == 1 && pop() == 'w', "and it is the one that repeats");
    hid_report(&d, up, 8);

    printf("the old PIT-counting clock still works when the PIT is not the tick\n");
    pit_reload = 65536u; usb_now_ms_v = 5000; mw_irq_ticks = 0;
    hid_report(&d, m_down, 8); pop();
    CHECK(d.rep_next == usb_now_ms() + 500 || d.rep_next == 5500, "the timer starts from the clock hid_kbd_tick() is given (%u)", d.rep_next);
    pit_reload = 1193;

    printf("host_hid_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
