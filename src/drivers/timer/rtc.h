/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef RTC_H
#define RTC_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"

/* ============================================================
 * CMOS real-time clock -- the same battery-backed chip that's kept
 * every PC's clock running since the original IBM AT, read through two
 * ports (0x70 selects a register, 0x71 reads/writes it). No network,
 * no NTP, no geolocation: just genuine hardware time, the way every OS
 * bootstraps its clock before it has anything fancier to sync against.
 * ============================================================ */

#define CMOS_ADDR 0x70
#define CMOS_DATA 0x71

static inline u8 cmos_read(u8 reg) {
    outb(CMOS_ADDR, reg);
    return inb(CMOS_DATA);
}

static inline int cmos_update_in_progress(void) {
    return cmos_read(0x0A) & 0x80;
}

typedef struct {
    int second, minute, hour;  /* hour is always normalized to 24-hour, 0-23 */
    int day, month, year;      /* year is a full 4-digit year */
    int weekday;                /* 0=Sunday .. 6=Saturday */
} rtc_time_t;

static inline u8 bcd_to_bin(u8 v) { return (u8)((v & 0x0F) + ((v >> 4) * 10)); }

/* Sakamoto's algorithm: a small, well-known closed-form way to get the
 * day of week from a date, used instead of trusting the CMOS's own
 * weekday register (which is notorious for being wired up inconsistently
 * across real BIOS/hardware vendors -- computing it ourselves from the
 * y/m/d we already trust sidesteps that whole mess). */
int compute_weekday(int y, int m, int d);

void rtc_read(rtc_time_t *out);

/* The clock as the FAT/DOS packed stamp mwfs.h stores in an inode (see "modified time" there). The RTC is read as the
 * hardware has it (no timezone offset): a file's stamp should not change when the user moves the clock setting. 0 means
 * "the RTC is unusable" (a year before 2000 cannot be packed), which MiniFiles shows as a dash. */
u32 rtc_dos_stamp(void);

int rtc_days_in_month(int y, int m);

/* Sets the CMOS clock to `t` (the same UTC reading rtc_read() gives; the time zone is the caller's business). Updates are halted while the
 * registers are written (status register B bit 7) and the format the chip is in (BCD or binary, 12 or 24 hours) is kept. The century is not
 * written (rtc_read() assumes 20xx). Used by the first-run setup (apps/oobe.h); the Date/Time sheet only reads the clock. */
static inline void cmos_write(u8 reg, u8 v) { outb(CMOS_ADDR, reg); outb(CMOS_DATA, v); }
static inline u8 bin_to_bcd(u8 v) { return (u8)(((v / 10) << 4) | (v % 10)); }
void rtc_write(const rtc_time_t *t);

#endif
