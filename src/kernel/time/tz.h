/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_TZ_H
#define MW_TZ_H
#include "drivers/timer/rtc.h"

/* tz.h -- time zones: the list Settings > Date/Time > Time Zone offers (the Windows 95 one, trimmed), each with its offset from UTC in MINUTES
 * (so India, Nepal, Newfoundland ... are right) and the daylight-saving rule of its region. The CMOS clock is read as UTC (rtc.h) and tz_local() turns it
 * into the time on the wall. The rules are the ones in force now: US (2nd Sunday of March 02:00 .. 1st Sunday of November 02:00, local), EU (last Sunday
 * of March .. last Sunday of October, 01:00 UTC), Australia (1st Sunday of October .. 1st Sunday of April, 02:00 standard time), New Zealand (last
 * Sunday of September .. 1st Sunday of April). Every other zone has none. A zone that observes it and has the \"automatically adjust\" box ticked
 * is one hour ahead while its rule says so. Needs rtc.h. */

enum { TZD_NONE = 0, TZD_US, TZD_EU, TZD_AU, TZD_NZ };
typedef struct { const char *name; short min; unsigned char dst; } tz_zone_t;

extern const tz_zone_t tz_zones[45];
#define TZ_N        ((int)(sizeof tz_zones / sizeof tz_zones[0]))
#define TZ_SEOUL    35

extern int tz_zone;
extern int tz_dst_auto;

/* t shifted by `minutes` (negative = earlier), carrying through the day, month and year; the weekday is recomputed. */
rtc_time_t tz_shift(rtc_time_t t, int minutes);

#define TZ_KEY(m, d, h) (((m) * 32 + (d)) * 24 + (h))

/* Is daylight saving in force in `zone` at the UTC instant `utc`? */
int tz_dst_on(rtc_time_t utc, int zone, int automatic);
int tz_minutes_for(rtc_time_t utc, int zone, int automatic);
/* The wall-clock time of `utc` in `zone` (what Settings shows for a zone not applied yet) and in the zone in use. */
rtc_time_t tz_local_for(rtc_time_t utc, int zone, int automatic);
rtc_time_t tz_local(rtc_time_t utc);

#endif
