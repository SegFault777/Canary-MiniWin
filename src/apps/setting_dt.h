/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_SETTING_DT_H
#define MW_APPS_SETTING_DT_H
#include "drivers/timer/rtc.h"

/* apps/setting_dt.h -- the Control Panel's "Date/Time Properties" sheet (1.1-alpha-14), drawn like the Windows 95 one: two tabs
 * (Date & Time, Time Zone -- a drop-down list of zones, a world map and the daylight-saving check box, as in Windows 95), a Date group with a month calendar, a Time group with an analog clock and the time in digits, and the
 * OK / Cancel / Apply buttons along the bottom.
 *
 * What it can and cannot do. The clock and the calendar SHOW the machine's time in the chosen zone. The zone and the 12/24-hour
 * choice are edited on a copy (dt_p_zone, dt_p_dst, dt_p_24): Apply copies them into tz_zone / tz_dst_auto / clock_24h, OK applies and goes back to the
 * icons, Cancel throws the copy away. The date and the time themselves are NOT set -- the CMOS clock is only read (src/drivers/timer/rtc.h) --
 * so clicking a day only highlights it, like any date picker that has nothing to submit.
 *
 * Built from the shared UI modules: the frame, tabs and OK / Cancel / Apply row of ui/sheet.h, the group boxes and buttons of ui/controls.h (and the zone
 * drop-down of the same file). Included by apps/setting.h after the window geometry (it uses setting_body_y() and setting_status_y()). */

int dt_dim(int y, int m);
int dt_dow(int y, int m, int d);

void dt_open(void);

typedef struct { const char *en, *ko; } dt_months_s;

/* the clock face: 60 dots, 12 squares, hour / minute hands, a thin red second hand */
void dt_clock(int cx, int cy, int R, const rtc_time_t *t);

/* the calendar: geometry shared by drawing and clicking */
typedef struct { int gx, gy, gw, gh, cx0, cw, cy0, ch, tx, tw; } dt_date_t;

/* ---- the Time Zone tab: [zone drop-down] / world map / [x] daylight saving ---- */
typedef struct { int cx, cy, cw, ch;  int mx0, my0, mw, mh;  int kx, ky; } dt_tzg_t;

void dt_draw(void);

/* The mouse button came up: fire the button that was pressed, but only if the pointer is still on it (drag away = cancel). */
void dt_release(int mx, int my);

/* 1 = handled; 0 = not mine. A press on a button only sinks it; the action happens in dt_release(). */
int dt_click(int mx, int my);

/* The mouse wheel while the zone list is open scrolls it (called from the input loop; 1 = used). */
int dt_wheel(int notches);

#endif
