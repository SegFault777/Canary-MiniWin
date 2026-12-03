/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_CLOCK_POPUP_H
#define MW_UI_CLOCK_POPUP_H

/* ui/clock_popup.h -- what pops up above the taskbar clock: the analog clock face of the Date/Time sheet and, under it, the month's
 * calendar with today in blue (as Windows 95's was a date line, this one shows the whole month). Clicking anywhere on it opens
 * Control Panel > Date/Time; clicking anywhere else just closes it. Needs apps/setting_dt.h (dt_clock, dt_dow, dt_dim). */

typedef struct { int x, y, w, h, cx, cy, R, ty, hy, gy, gx, cw, ch, rows; } clockpop_geo_t;

int clockpop_hit(int px, int py);

void draw_date_popup(void);

#endif
