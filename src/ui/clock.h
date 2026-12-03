/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_CLOCK_H
#define MW_UI_CLOCK_H
#include "drivers/timer/rtc.h"
#include "kernel/types.h"

/* ui/clock.h -- the taskbar clock (CMOS time, time zone) and its date popup.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * Clock -- bottom-right of the taskbar. Real CMOS hardware time (see
 * rtc.h), not a simulated tick counter. There's deliberately no
 * "automatic" timezone-by-location here: that would need a working
 * HTTP client to ask some geolocation service where in the world this
 * machine is, and this kernel's network stack (see src/net/core/net_stack.h)
 * goes up through ARP/IP/ICMP/UDP/DHCP but doesn't speak TCP or HTTP
 * yet. So instead, the timezone is a plain manual UTC offset, set in
 * SETTING.MWP > Date/Time > Time Zone (a list of zones, tz.h), and applied to
 * the CMOS reading via tz_local(). Honest > fake.
 * ============================================================ */
/* the zone in use (tz_zone, tz_dst_auto) lives in tz.h */
extern int clock_popup_open;

extern const char *month_names_en[12];

void append_str(char *out, u32 *len, u32 outsz, const char *s);
void append_uint(char *out, u32 *len, u32 outsz, int v);
void append_uint2(char *out, u32 *len, u32 outsz, int v);

/* "3:45 PM" (English) or "오후 3:45" (Korean) -- what the taskbar shows; "15:45" in both with Settings > Display > Clock set to 24-hour. */
extern int clock_24h;
void format_clock_time(rtc_time_t *t, char *out, u32 outsz);

/* "Monday, September 14, 2026" (English) or "2026년 9월 14일 월요일"
 * (Korean) -- shown in the popup when the clock is clicked. */
void format_full_date(rtc_time_t *t, char *out, u32 outsz);

void build_tz_label(char *out, u32 outsz);

#define CLOCK_W  88
#define CLOCK_H  14
#define CLOCK_X  (VGA_WIDTH - CLOCK_W - 3)
#define CLOCK_Y  (TASKBAR_Y + 2)

int clock_hit(int px, int py);

/* The little yellow loudspeaker in front of the time (the Windows 95 tray look). 11x8; '#' outline, 'y' body, 'w' sound waves.
 * It is only a picture: MiniWin has no sound driver yet. */
void draw_tray_speaker(int x, int y);

#endif
