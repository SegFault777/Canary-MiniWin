/* SPDX-License-Identifier: GPL-3.0-only */
/* @mwp title: FsLoad */
/* @mwp abi: 3 */
/* @mwp ring3 */
/* fsload.c -- test program of tools/test/qemu_fslock.sh (1.1-alpha-15-ac): for ever, writes a 16 KB file whose bytes depend on the round, reads it back
 * and compares. One serial line per round: "FSLOAD ok=N bad=M". */
#include "miniwin.h"

#define BYTES 16384u                     /* small: the volume has about 113 KB free, and the test keeps up to four copies */

static char *put(char *p, const char *s) { while (*s) *p++ = *s++; return p; }
static char *num(char *p, unsigned v) { char d[10]; int n = 0; do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v); while (n) *p++ = d[--n]; return p; }

void mwp_entry(void) {
    unsigned char *out = sys.mem_alloc(BYTES), *in = sys.mem_alloc(BYTES);
    unsigned ok = 0, bad = 0;
    if (!out || !in) { sys.log("FSLOAD no memory"); return; }
    for (unsigned round = 1;; round++) {
        for (unsigned i = 0; i < BYTES; i++) out[i] = (unsigned char)(i * 7u + (i >> 9) + round);
        int w = sys.file_write("/home/fsload.bin", out, BYTES), r = sys.file_read("/home/fsload.bin", in, BYTES);
        int same = w == 0 && r == (int)BYTES;
        for (unsigned i = 0; same && i < BYTES; i++) same = in[i] == out[i];
        if (same) ok++; else bad++;
        if (!same) { char m[64], *q = put(m, "FSLOAD-ERR w="); if (w < 0) q = put(q, "-"); q = num(q, (unsigned)(w < 0 ? -w : w)); q = put(q, " r="); if (r < 0) q = put(q, "-"); q = num(q, (unsigned)(r < 0 ? -r : r)); *q = 0; sys.log(m); }
        char line[64], *p = put(line, "FSLOAD ok="); p = num(p, ok); p = put(p, " bad="); p = num(p, bad); *p = 0;
        sys.log(line);
        mw_fill_screen(mw_ui_color(MW_TH_FACE));
        mw_text(10, 10, line, mw_ui_color(MW_TH_TEXT));
        sys.present();
    }
}
