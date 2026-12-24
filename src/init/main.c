/* SPDX-License-Identifier: GPL-3.0-only */
/* main.c -- MiniWin's kernel entry: kmain() is boot + loop and nothing else.
 *
 * Since 1.1-alpha-15 the kernel is no longer one translation unit: every module is a header (the interface) plus a .c, compiled on
 * its own and linked by build.sh (docs/en/dev/ARCHITECTURE.md). The order of the includes below means nothing any more; each header
 * includes what it needs (tools/test/check_headers.sh checks that). The boot is split into three small pieces:
 *   init/early.c   clear the buffers that are not in .bss
 *   init/init.c    kernel_boot() (platform/pc/firmware/boot.h), the scheduler tick, the pointer, the first frame
 *   init/main.c    this loop: forever { poll the devices; run the program in the window; draw; pace }
 */
#include "kernel/cpu.h"
#include "kernel/types.h"
#include "init/early.h"
#include "init/init.h"
#include "drivers/input/pointer.h"              /* mx / my */
#include "drivers/input/mouse.h"                /* mouse_left / mouse_right */
#include "apps/notepad/file_menu.h"             /* status */
#include "ui/input.h"                           /* tick, handle_mouse(), handle_keyboard() */
#include "ui/compose.h"                         /* render_frame() */
#include "drivers/bus/usb/core.h"               /* usb_poll() */
#include "net/core/net_stack.h"                 /* net_stack_poll() */
#include "apps/mwpm.h"                          /* mwpm_poll() */
#include "apps/terminal.h"                      /* term_install_poll() */
#include "apps/web/page.h"                      /* web_poll() */
#include "apps/progwin.h"                       /* pw_step() */
#include "kernel/core/sysinfo.h"                /* sysinfo_tsc32(), sysinfo_account() */
#include "lib/string/util.h"                    /* delay() */
#ifdef MW_AUTOTEST_URL
#include "apps/web/autotest.h"                  /* mw_autotest_step() */
#endif

void kmain(void) {
    mw_early_init();
    mw_init();
    while (1) {
        u32 pass_start = sysinfo_tsc32();          /* for `fetch`'s CPU load: work vs the pacing spin below */
        tick++;
        mw_irq_enable();   /* (a program that was preempted or slept inside an interrupt gate left them off) */
        usb_poll();                                /* USB reports -> the same key/mouse state PS/2 fills */
        handle_mouse();
        handle_keyboard();
        net_stack_poll();                          /* drains and dispatches any received frames: ARP, IP/ICMP/UDP/TCP, DHCP */
        term_install_poll();                       /* advances a running `os-inst` a few sectors (src/drivers/storage/os_inst.h) */
        mwpm_poll();                               /* the download of `mwpm update` */
        web_poll();                                /* whatever MiniWeb has outstanding: a DNS lookup, an HTTP fetch, or nothing */
        { const char *pn = pw_step(mx, my, mouse_left, mouse_right);    /* the program in the window, if any, runs until it yields (apps/progwin.h) */
          if (pn) status = pn; }
#ifdef MW_AUTOTEST_URL
        mw_autotest_step();
#endif
        render_frame(mx, my, status);
        u32 work_end = sysinfo_tsc32();
        delay(2000);                               /* the loop's real-world speed varies a lot by CPU; double_click_window is scaled to match */
        sysinfo_account(work_end - pass_start, sysinfo_tsc32() - work_end);
    }
}
