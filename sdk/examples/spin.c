/* SPDX-License-Identifier: GPL-3.0-only */
/* @mwp title: Spin */
/* @mwp abi: 3 */
/* @mwp ring3 */
/* spin.c -- a ring-3 program that never gives the CPU back (SDK example, 1.1-alpha-15). It draws one frame and then loops for ever, without present(),
 * key_poll() or sleep_ms(). Before the scheduler that froze the whole OS; now the timer interrupt takes it off the CPU when its quantum is up,
 * the desktop keeps running, and the window can be closed. `ps` in MiniShell shows it using all its time at a lower and lower priority.
 *   sdk/build.sh sdk/examples/spin.c        sdk/install.sh sdk/examples/spin.c SPIN.MWP */
#include "miniwin.h"

void mwp_entry(void) {
    mw_fill_screen(mw_ui_color(MW_TH_FACE));
    mw_text(10, 10, "I loop for ever without present().", mw_ui_color(MW_TH_TEXT));
    mw_text(10, 28, "The timer takes the CPU from me;", mw_ui_color(MW_TH_TEXT));
    mw_text(10, 46, "close this window to stop me.", mw_ui_color(MW_TH_TEXT));
    sys.present();
    volatile u32 n = 0;
    for (;;) {                                       /* the same grey again and again: most of the time is now inside a system call (kernel preemption) */
        sys.fill_rect(10, 80, 420, 260, mw_ui_color(MW_TH_FACE));
        n++;
    }
}
