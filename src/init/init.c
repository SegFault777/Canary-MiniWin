/* SPDX-License-Identifier: GPL-3.0-only */
#include "init/init.h"
#include "kernel/types.h"
#include "platform/pc/firmware/boot.h"          /* kernel_boot() */
#include "arch/i386/irq/timer.h"                /* timer_irq_init() */
#include "drivers/console/vga.h"                /* VGA_WIDTH / VGA_HEIGHT */
#include "drivers/input/pointer.h"              /* mx / my */
#include "apps/notepad/file_menu.h"             /* status (the line at the bottom of the screen) */
#include "ui/compose.h"                         /* render_frame() */

void mw_init(void) {
    kernel_boot();
    timer_irq_init();                              /* the scheduler's tick; interrupts are on from here (arch/i386/irq/timer.h) */
    mx = VGA_WIDTH / 2; my = VGA_HEIGHT / 2;       /* the pointer starts in the middle of the screen the loader gave us */
    render_frame(mx, my, status);
}
