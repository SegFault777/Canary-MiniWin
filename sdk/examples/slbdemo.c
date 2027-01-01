/* SPDX-License-Identifier: GPL-3.0-only */
/* slbdemo.c -- uses a shared library (SDK 4.0).
 *   sdk/install.sh sdk/examples/slbdemo.c SLBDEMO.mwp
 *   tools/build_slb.sh sdk/examples/slb/mathlib.c && python3 tools/install_slb.py build/os-image.img slbdemo build/mathlib.slb */
/* @mwp large */
#include "../include/miniwin.h"

void mwp_entry(void) {
    mw_lib_t m;
    int (*add)(int, int) = 0, (*cube)(int) = 0, *calls = 0;
    const char *(*word)(int) = 0;
    int open = mw_lib_open(&m, "mathlib.slb");
    if (open) { add = mw_lib_sym(&m, "add"); cube = mw_lib_sym(&m, "cube"); word = mw_lib_sym(&m, "word"); calls = mw_lib_sym(&m, "calls"); }
    char a[96], tmp[12]; int la = 0; a[0] = 0;
    if (add && cube && word && calls) {
        mw_append(a, &la, "add(2,3)="); mw_append(a, &la, mw_itoa(add(2, 3), tmp));
        mw_append(a, &la, "  cube(7)="); mw_append(a, &la, mw_itoa(cube(7), tmp));
        mw_append(a, &la, "  word(2)="); mw_append(a, &la, word(2));
        mw_append(a, &la, "  calls="); mw_append(a, &la, mw_itoa(*calls, tmp));
    } else mw_append(a, &la, "mathlib.slb could not be loaded.");
    for (;;) {
        mw_fill_screen(MW_FACE);
        mw_text(12, 16, "Shared library: mathlib.slb", MW_BLACK);
        mw_text(12, 40, a, MW_BLACK);
        mw_text(12, 70, "Press ESC", MW_SHADOW);
        sys.present();
        if (sys.key_poll() == MW_KEY_ESC) break;
    }
    mw_lib_close(&m);
}
