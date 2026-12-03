/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_DRIVERS_INPUT_POINTER_H
#define MW_DRIVERS_INPUT_POINTER_H

/* drivers/input/pointer.h -- where the mouse pointer is on the screen (pixels, 0 .. VGA_WIDTH-1 / VGA_HEIGHT-1). The main loop moves it
 * (ui/input.h, from the PS/2 or USB mouse) and everything that draws or hit-tests the desktop reads it. */
extern int mx;
extern int my;

#endif
