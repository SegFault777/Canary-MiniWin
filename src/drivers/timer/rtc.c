/* SPDX-License-Identifier: GPL-3.0-only */
/* rtc.c -- the definitions of drivers/timer/rtc.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "platform/acpi/tables.h"
#include "drivers/timer/rtc.h"
#include "kernel/types.h"

/* Sakamoto's algorithm: a small, well-known closed-form way to get the
 * day of week from a date, used instead of trusting the CMOS's own
 * weekday register (which is notorious for being wired up inconsistently
 * across real BIOS/hardware vendors -- computing it ourselves from the
 * y/m/d we already trust sidesteps that whole mess). */
int compute_weekday(int y, int m, int d) {
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y -= 1;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

#ifdef MW_AARCH64
/* 1.1-alpha-15-w: QEMU virt's PL031 real-time clock (0x09010000): its data register counts seconds since 1970-01-01 UTC. */
/* The PL031 sits at QEMU virt's address; a real machine describes its clock in the DSDT, which this kernel does not interpret. So the address is checked before it is trusted: a PrimeCell peripheral
 * carries its identity in the last registers (PeriphID 0xFE0..0xFEC: part number 0x031, designer ARM; PrimeCellID 0xFF0..0xFFC: 0x0D 0xF0 0x05 0xB1). Anything else there -- other hardware, or nothing
 * (a read of an unmapped address can be a fatal bus error on real hardware, so the probe is also skipped when the firmware's tables did not describe this machine as QEMU virt) -- means no clock:
 * 2000-01-01 00:00:00. */
static int pl031_present(void) {
    static int known = -1;
    if (known < 0) {
        const acpi_info_t *a = acpi_info();
        if (!(a->ok && a->oem[0] == 'B' && a->oem[1] == 'O' && a->oem[2] == 'C' && a->oem[3] == 'H' && a->oem[4] == 'S')) { known = 0; return 0; }     /* not QEMU's tables: do not touch an address that is only QEMU's */
        volatile u32 *r = (volatile u32 *)0x09010000ul;
        known = (r[0xFE0 / 4] & 0xFF) == 0x31 && (r[0xFE4 / 4] & 0xF0) == 0x10 && (r[0xFF0 / 4] & 0xFF) == 0x0D && (r[0xFF4 / 4] & 0xFF) == 0xF0 && (r[0xFF8 / 4] & 0xFF) == 0x05 && (r[0xFFC / 4] & 0xFF) == 0xB1;
    }
    return known;
}
void rtc_read(rtc_time_t *out) {
    u32 t = pl031_present() ? *(volatile u32 *)0x09010000ul : 946684800u;
    u32 days = t / 86400u, rem = t % 86400u;
    out->hour = (int)(rem / 3600u); out->minute = (int)(rem % 3600u / 60u); out->second = (int)(rem % 60u);
    out->weekday = (int)((days + 4u) % 7u);                      /* 1970-01-01 was a Thursday */
    i32 z = (i32)days + 719468; i32 era = z / 146097; u32 doe = (u32)(z - era * 146097);        /* days -> civil date (Howard Hinnant's algorithm) */
    u32 yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    i32 y = (i32)yoe + era * 400; u32 doy = doe - (365u * yoe + yoe / 4u - yoe / 100u), mp = (5u * doy + 2u) / 153u;
    out->day = (int)(doy - (153u * mp + 2u) / 5u + 1u); out->month = (int)(mp < 10u ? mp + 3u : mp - 9u); out->year = y + (out->month <= 2);
}
void rtc_write(const rtc_time_t *t) { (void)t; }                 /* (the PL031 of QEMU is set from the host) */
#else
void rtc_read(rtc_time_t *out) {
    /* Wait out any in-progress update so we don't catch the clock
     * mid-tick and read a torn value -- bounded, same busy-wait
     * philosophy as every other hardware poll in this kernel. In
     * practice this almost always exits on the very first check: the
     * update-in-progress flag is only set for a few hundred
     * microseconds, once a second. */
    for (u32 i = 0; i < 1000000 && cmos_update_in_progress(); i++) { }

    u8 sec = cmos_read(0x00);
    u8 min = cmos_read(0x02);
    u8 hour = cmos_read(0x04);
    u8 day = cmos_read(0x07);
    u8 month = cmos_read(0x08);
    u8 year = cmos_read(0x09);
    u8 status_b = cmos_read(0x0B);

    int is_binary = status_b & 0x04;
    int is_24hr = status_b & 0x02;
    int pm = hour & 0x80; /* only meaningful in 12-hour mode; harmless to compute otherwise */
    hour &= 0x7F;

    if (!is_binary) {
        sec = bcd_to_bin(sec);
        min = bcd_to_bin(min);
        hour = bcd_to_bin(hour);
        day = bcd_to_bin(day);
        month = bcd_to_bin(month);
        year = bcd_to_bin(year);
    }
    if (!is_24hr) {
        hour %= 12;
        if (pm) hour += 12;
    }

    out->second = sec;
    out->minute = min;
    out->hour = hour;
    out->day = day;
    out->month = month;
    out->year = 2000 + year; /* CMOS only gives 2 digits; this project's
                               * timeframe makes "assume 21st century" a
                               * safe bet rather than bothering with the
                               * inconsistently-implemented century register */
    out->weekday = compute_weekday(out->year, out->month, out->day);
}

/* The clock as the FAT/DOS packed stamp mwfs.h stores in an inode (see "modified time" there). The RTC is read as the
 * hardware has it (no timezone offset): a file's stamp should not change when the user moves the clock setting. 0 means
 * "the RTC is unusable" (a year before 2000 cannot be packed), which MiniFiles shows as a dash. */
#endif
u32 rtc_dos_stamp(void) {
    rtc_time_t t;
    rtc_read(&t);
    if (t.year < 2000 || t.year > 2107 || t.month < 1 || t.month > 12 || t.day < 1 || t.day > 31) return 0;
    return ((u32)(t.year - 1980) << 25) | ((u32)t.month << 21) | ((u32)t.day << 16) | ((u32)t.hour << 11) | ((u32)t.minute << 5) | ((u32)t.second >> 1);
}

static int rtc_is_leap_year(int y) {
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

int rtc_days_in_month(int y, int m) {
    static const int dim[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && rtc_is_leap_year(y)) return 29;
    return dim[m - 1];
}

/* Applies a whole-hour UTC offset to a reading, correctly rolling the
 * date forward or back across a midnight boundary (and across month/
 * year boundaries too) when the offset pushes the hour out of 0-23.
 * There's no automatic geolocation-based timezone here -- this kernel
 * has no IP/DNS/HTTP stack yet to ask anyone where it is -- so
 * offset_hours comes from a manual setting (SETTING.MWP > SYSTEM >
 * Time Zone) instead. */
static rtc_time_t rtc_apply_offset(rtc_time_t t, int offset_hours) {
    int h = t.hour + offset_hours;
    if (h >= 24) {
        h -= 24;
        t.day += 1;
        if (t.day > rtc_days_in_month(t.year, t.month)) {
            t.day = 1;
            t.month += 1;
            if (t.month > 12) { t.month = 1; t.year += 1; }
        }
    } else if (h < 0) {
        h += 24;
        t.day -= 1;
        if (t.day < 1) {
            t.month -= 1;
            if (t.month < 1) { t.month = 12; t.year -= 1; }
            t.day = rtc_days_in_month(t.year, t.month);
        }
    }
    t.hour = h;
    t.weekday = compute_weekday(t.year, t.month, t.day);
    return t;
}

#ifndef MW_AARCH64
void rtc_write(const rtc_time_t *t) {
    for (u32 i = 0; i < 1000000 && cmos_update_in_progress(); i++) { }
    u8 b = cmos_read(0x0B);
    int bin = b & 0x04, h24 = b & 0x02;
    u8 hour = (u8)t->hour, pm = 0;
    if (!h24) { pm = hour >= 12; hour %= 12; if (hour == 0) hour = 12; }
    u8 sec = (u8)t->second, min = (u8)t->minute, day = (u8)t->day, mon = (u8)t->month, yr = (u8)(t->year % 100), wd = (u8)(compute_weekday(t->year, t->month, t->day) + 1);
    if (!bin) { sec = bin_to_bcd(sec); min = bin_to_bcd(min); hour = bin_to_bcd(hour); day = bin_to_bcd(day); mon = bin_to_bcd(mon); yr = bin_to_bcd(yr); wd = bin_to_bcd(wd); }
    if (!h24 && pm) hour |= 0x80;
    cmos_write(0x0B, (u8)(b | 0x80));
    cmos_write(0x00, sec); cmos_write(0x02, min); cmos_write(0x04, hour);
    cmos_write(0x06, wd); cmos_write(0x07, day); cmos_write(0x08, mon); cmos_write(0x09, yr);
    cmos_write(0x0B, (u8)(b & ~0x80));
}
#endif

