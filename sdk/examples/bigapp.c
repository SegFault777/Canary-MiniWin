/* SPDX-License-Identifier: GPL-3.0-only */
/* bigapp.c -- a large program (SDK 4.0, API v5, ABI 4): 90 KB of constant data and 150 KB of zeroed globals, far over the 60 KB of the old slot.
 * It checks both and shows the folder it lives in (sys.app_dir).
 *   sdk/install.sh sdk/examples/bigapp.c BIGAPP.mwp */
/* @mwp large */
#include "../include/miniwin.h"

#define TABLE 90000
#define ZEROED 150000
static const unsigned char table[TABLE] = { [0 ... TABLE - 1] = 7 };
static unsigned char zeroed[ZEROED];

void mwp_entry(void) {
    u32 sum = 0, dirty = 0;
    for (int i = 0; i < TABLE; i++) sum += ((const volatile unsigned char *)table)[i];
    for (int i = 0; i < ZEROED; i++) { dirty += ((volatile unsigned char *)zeroed)[i]; ((volatile unsigned char *)zeroed)[i] = 1; }
    for (;;) {
        char a[80], b[80], tmp[12]; int la = 0, lb = 0; a[0] = b[0] = 0;
        mw_append(a, &la, "90 KB of data: "); mw_append(a, &la, sum == 7u * TABLE ? "ok" : "BAD");
        mw_append(a, &la, ", zeroed globals: "); mw_append(a, &la, dirty ? "BAD" : "ok");
        mw_append(b, &lb, "API v"); mw_append(b, &lb, mw_itoa((int)sys.abi_version, tmp)); mw_append(b, &lb, ", folder "); mw_append(b, &lb, sys.app_dir);
        mw_fill_screen(MW_FACE);
        mw_text(12, 16, a, MW_BLACK);
        mw_text(12, 40, b, MW_BLACK);
        mw_text(12, 70, "Press ESC", MW_SHADOW);
        sys.present();
        if (sys.key_poll() == MW_KEY_ESC) break;
    }
}
