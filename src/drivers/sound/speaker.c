/* SPDX-License-Identifier: GPL-3.0-only */
/* speaker.c -- the definitions of drivers/sound/speaker.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/sound/speaker.h"

/* PIT channel 2, configured for square-wave output. The chip's input
 * clock is a fixed ~1.193182 MHz no matter what CPU you're on, so this
 * divisor math is the same on real 1981 hardware and inside QEMU. */
int sound_enabled = 1;      /* Settings > Sound > Beep: programs' mw beep() is silent when this is 0 */

