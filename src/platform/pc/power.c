/* SPDX-License-Identifier: GPL-3.0-only */
/* power.c -- the definitions of platform/pc/power.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/storage/blk.h"
#include "platform/pc/power.h"
#include "kernel/cpu.h"
#include "arch/i386/cpu/io.h"
#include "drivers/console/vga.h"
#include "gfx/font/font_ko.h"
#include "lib/lang/lang.h"
#include "platform/pc/acpi/acpi.h"
#include "ui/theme.h"

/* Real reboot: pulse the keyboard controller's reset line. The 8042
 * chip has a spare output pin wired straight to the CPU's RESET input --
 * BIOSes and boot sectors have used this exact trick since long before
 * ACPI existed, and it still works in QEMU and on real hardware alike. */
void system_restart(void) {
    if (blk_guard) blk_guard();                    /* a program's file write is completed before the power goes */
#ifdef MW_AARCH64
    mw_psci(0x84000009u);        /* PSCI SYSTEM_RESET: no keyboard controller here */
#else
    while (inb(0x64) & 0x02) { } /* wait for the input buffer to clear */
    outb(0x64, 0xFE);
#endif
    for (;;) { mw_cpu_halt(); } /* belt-and-suspenders, in case the pulse didn't take */
}

/* Real shutdown: paint the classic message first (it is what stays on screen when power cannot be cut, e.g. firmware
 * without ACPI tables), then ask the machine to power off -- ACPI S5, or the hypervisor power-off ports (acpi.h). If that
 * works the screen simply goes dark; if it does not, the message was true and the CPU stops, as it did before 1.1-alpha-5. */
void system_shutdown(void) {
    if (blk_guard) blk_guard();                    /* a program's file write is completed before the power goes */
    mw_irq_disable();
    bb_fillrect(0, 0, VGA_WIDTH, VGA_HEIGHT, TH_CONSOLE);
    ko_draw_mixed_string(20, 96, t(STR_SAFE_TO_TURN_OFF), TH_CONSOLE_TEXT);
    vga_present();
    acpi_poweroff();
    for (;;) { mw_cpu_halt(); }
}

