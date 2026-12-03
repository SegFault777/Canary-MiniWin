/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_MWP_TRAILER_H
#define MW_MWP_TRAILER_H
#include "kernel/types.h"

/* mwp_trailer.h -- parsing and validating the metadata trailer of a .mwp. Split out of mwp.h so tools/test/host_mwp_test.c can run it
 * on ordinary arrays (under ASan) against files made by tools/mwp_pack.py and against thousands of damaged ones: the whole point of the
 * validation is that NOTHING in the trailer can make the kernel read outside the file. Needs only u8/u16/u32. */

/* The optional metadata trailer tools/mwp_pack.py appends to a .mwp (icon, title, minimum ABI; layout in that file's header and in
 * docs/en/dev/MWP-PROGRAMS.md). Parses and VALIDATES it against the file's own length: every offset must lie between the end of the program
 * and the trailer, so a damaged or hostile trailer can never make the kernel read outside the file. Returns 1 with *out filled in, 0 if
 * the file has no (valid) trailer -- which is every program built before alpha-11, and they run exactly as before. */
typedef struct { u32 payload_len, icon16_off, icon32_off, title_off, min_abi; u16 flags; } mwp_trailer_t;
int mwp_trailer_parse(const u8 *img, u32 len, mwp_trailer_t *out);

#endif
