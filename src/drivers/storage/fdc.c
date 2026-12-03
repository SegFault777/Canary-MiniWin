/* SPDX-License-Identifier: GPL-3.0-only */
/* fdc.c -- the definitions of drivers/storage/fdc.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/storage/fdc.h"
#include "arch/i386/cpu/io.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/serial/serial.h"
#include "drivers/storage/ahci.h"
#include "kernel/types.h"

int fd_dev_count = 0;

static int fd_inited = 0;

u8  fd_drive = 0;                  /* BIOS drive number of the boot floppy: 0 = A:, 1 = B: */

int fd_cyl = -1;                   /* the head's current cylinder, -1 = unknown (needs a recalibrate) */

int fd_motor = 0;

int fd_cache_track = -1;           /* which track the 9 KB buffer holds, -1 = none */

/* SENSE INTERRUPT STATUS: how a polled driver learns that a seek/recalibrate finished (and clears the controller's latch). */
int fdc_sense(u8 *st0, u8 *pcn) {
    if (!fdc_out(0x08)) return 0;
    int a = fdc_in();
    if (a < 0) return 0;
    *st0 = (u8)a;
    if ((a & 0xC0) == 0x80) { *pcn = 0; return 1; }       /* "invalid": nothing was pending, and no second byte follows */
    int b = fdc_in();
    if (b < 0) return 0;
    *pcn = (u8)b;
    return 1;
}

/* One READ/WRITE DATA command for `nsec` sectors starting at sector `first` (1-based) of (cyl, head). 1 = completed. */
static inline int fdc_transfer(int cyl, int head, int first, int nsec, int write) {
    MW_BARRIER();
    fdc_dma(write ? (u32)FD_SECT_BUF : (u32)FD_TRACK_BUF, (u32)nsec * 512u, !write);
    u8 cmd[9] = { write ? 0x45 : 0x46, (u8)((head << 2) | fd_drive), (u8)cyl, (u8)head, (u8)first, 2, (u8)(first + nsec - 1), 0x1B, 0xFF };
    for (int i = 0; i < 9; i++) if (!fdc_out(cmd[i])) return 0;
    u8 r[7];
    for (int i = 0; i < 7; i++) { int v = fdc_in(); if (v < 0) return 0; r[i] = (u8)v; }
    MW_BARRIER();
    u8 ic = r[0] & 0xC0;
    if (ic == 0) return 1;
    return ic == 0x40 && r[1] == 0x80 && r[2] == 0;       /* ran to the end of the cylinder: "end of track" is not an error */
}

/* Reads track `track` (= cylinder * 2 + head) into the cache. 1 = ok. */
int fd_load_track(int track) {
    if (fd_cache_track == track) return 1;
    fd_cache_track = -1;
    fdc_motor_on();
    for (int attempt = 0; attempt < 4; attempt++) {
        if (attempt == 2) fd_cyl = -1;                    /* the head may have lost its place: recalibrate on the third try */
        if (!fdc_seek(track >> 1)) continue;
        if (fdc_transfer(track >> 1, track & 1, 1, FD_SPT, 0)) { fd_cache_track = track; return 1; }
    }
    return 0;
}

int fd_write(int i, u32 lba, const void *buf) {
    if (i != 0 || i >= fd_dev_count || lba >= FD_SECTORS) return 0;
    int track = (int)(lba / FD_SPT), sect = (int)(lba % FD_SPT);
    u8 *b = FD_SECT_BUF; const u8 *s = (const u8 *)buf;
    for (int k = 0; k < 512; k++) b[k] = s[k];
    fdc_motor_on();
    for (int attempt = 0; attempt < 4; attempt++) {
        if (attempt == 2) fd_cyl = -1;
        if (!fdc_seek(track >> 1)) continue;
        if (fdc_transfer(track >> 1, track & 1, sect + 1, 1, 1)) {
            if (fd_cache_track == track) { u8 *c = FD_TRACK_BUF + sect * 512; for (int k = 0; k < 512; k++) c[k] = s[k]; }
            return 1;
        }
    }
    fd_cache_track = -1;
    return 0;
}

/* Registers the floppy the machine booted from (BIOS drive 00h/01h, geometry as the boot loader saw it), if it is a
 * standard 1.44 MB one. Safe to call twice. */
void fd_init(void) {
    if (fd_inited) return;
    fd_inited = 1;
    u8 drive = MW_BOOT_INFO8(0x0500);                     /* the BIOS boot drive, saved by boot.asm */
    if (drive >= 2) return;                               /* booted from a hard disk: no floppy is touched */
    u8 spt = MW_BOOT_INFO8(0x050C), heads = MW_BOOT_INFO8(0x050D);
    if (spt != FD_SPT || heads != FD_HEADS) {
        serial_puts("[FDC] the boot floppy is not a 1.44 MB disk (BIOS geometry "); serial_put_dec(spt); serial_putc('/'); serial_put_dec(heads);
        serial_puts("): not supported\n");
        return;
    }
    fd_drive = drive;
    fdc_reset();
    fd_dev_count = 1;
    serial_puts("[FDC] fd1 = the boot floppy (drive "); serial_put_dec(drive); serial_puts("), 2880 sectors\n");
}

