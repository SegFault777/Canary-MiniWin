/* SPDX-License-Identifier: GPL-3.0-only */
/* ata.c -- the definitions of drivers/storage/ata.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/storage/ata.h"
#include "arch/i386/cpu/io.h"
#include "kernel/types.h"

const ata_pos_t ata_positions[ATA_POSITIONS] = {
    { 0x1F0, 0x3F6, 0 }, { 0x1F0, 0x3F6, 1 }, { 0x170, 0x376, 0 }, { 0x170, 0x376, 1 },
};

/* Reads one 512-byte sector at ABSOLUTE `lba` of the device at (io, slave). Returns 1 if it worked, 0 if the
 * drive reported an error, a fault, or stopped answering (every status wait is bounded by ATA_POLL_LIMIT). */
int ata_at_read(u16 io, u8 slave, u32 lba, void *buf) {
    for (int attempt = 0; attempt < 4; attempt++) {
        if (!ata_at_wait_bsy_clear(io)) return 0; /* drive never settled -- retrying a dead drive 4x just makes the wait 4x longer */
        ata_at_select_lba(io, slave, lba);
        outb(io + ATA_R_COMMAND, ATA_CMD_READ_SECTORS);
        if (!ata_at_wait_drq(io)) return 0; /* real ERR status (or silence) -- not what the retry is for, fail now */

        u16 *p = (u16*)buf;
        for (int i = 0; i < 256; i++) {
            p[i] = inw(io + ATA_R_DATA);
        }

        if (p[0] != 0 || p[1] != 0) return 1; /* looks like real data */
        /* looked like a zeroed sector -- try once more rather than trust it, unless this was already the last attempt */
    }
    return 1; /* out of retries -- hand back whatever the last attempt read rather than failing outright; a genuinely
               * blank sector (an empty document/program slot, say) is a real, valid thing for a caller to read back,
               * and the callers that care about a nonzero magic number already check for that themselves */
}

/* Writes one 512-byte sector at ABSOLUTE `lba` of the device at (io, slave). Returns 1 on success, 0 on any
 * error/fault/timeout (the old version could only ever say 1 or hang). */
int ata_at_write(u16 io, u8 slave, u32 lba, const void *buf) {
    if (!ata_at_wait_bsy_clear(io)) return 0;
    ata_at_select_lba(io, slave, lba);
    outb(io + ATA_R_COMMAND, ATA_CMD_WRITE_SECTORS);
    if (!ata_at_wait_drq(io)) return 0;

    const u16 *p = (const u16*)buf;
    for (int i = 0; i < 256; i++) {
        outw(io + ATA_R_DATA, p[i]);
    }

    if (!ata_at_wait_bsy_clear(io)) return 0;   /* the sector never finished landing */
    outb(io + ATA_R_COMMAND, ATA_CMD_CACHE_FLUSH);
    if (!ata_at_wait_bsy_clear(io)) return 0;   /* ...or the flush never finished -- either way, don't claim success */
    return (inb(io + ATA_R_STATUS) & (ATA_SR_ERR | ATA_SR_DF)) ? 0 : 1;
}

/* Returns 1 and fills *id if a plain ATA disk answers at position `p`. Returns 0 for an empty position, a
 * floating bus, an ATAPI device (CD/DVD: signature 0x14/0xEB), a SATA device behind an AHCI-mode controller
 * (0x3C/0xC3 -- not reachable through these legacy ports), or a disk without LBA support. */
int ata_at_identify(const ata_pos_t *p, ata_ident_t *id) {
    u16 io = p->io;
    outb(io + ATA_R_DRIVE_HEAD, (u8)(0xA0 | (p->slave ? 0x10 : 0)));
    ata_at_delay(io);
    u8 st = inb(io + ATA_R_STATUS);
    if (st == 0xFF || st == 0x00) return 0;                 /* nothing drives the bus / no device selected */
    outb(io + ATA_R_SECCOUNT, 0); outb(io + ATA_R_LBA_LO, 0); outb(io + ATA_R_LBA_MID, 0); outb(io + ATA_R_LBA_HI, 0);
    outb(io + ATA_R_COMMAND, ATA_CMD_IDENTIFY);
    ata_at_delay(io);
    if (inb(io + ATA_R_STATUS) == 0) return 0;              /* the drive does not exist */
    if (!ata_at_wait_bsy_clear(io)) return 0;
    if (inb(io + ATA_R_LBA_MID) != 0 || inb(io + ATA_R_LBA_HI) != 0) return 0;   /* ATAPI / SATA signature: not ours */
    if (!ata_at_wait_drq(io)) return 0;

    u16 w[256];
    for (int i = 0; i < 256; i++) w[i] = inw(io + ATA_R_DATA);
    if (!(w[49] & 0x0200)) return 0;                        /* no LBA support */

    u32 total = (u32)w[60] | ((u32)w[61] << 16);
    if ((w[83] & 0x0400) && (w[102] | w[103])) total = 0x0FFFFFFFu;             /* 48-bit disk bigger than 2^32 sectors (words 102/103 are bits 32-47 of the count) */
    else if (w[83] & 0x0400) { u32 t48 = (u32)w[100] | ((u32)w[101] << 16); if (t48) total = t48; }
    if (total > 0x0FFFFFFFu) total = 0x0FFFFFFFu;           /* all this driver can address (LBA28) */
    id->sectors = total;

    int n = 0;
    for (int i = 27; i <= 46; i++) { id->model[n++] = (char)(w[i] >> 8); id->model[n++] = (char)(w[i] & 0xFF); }
    while (n > 0 && (id->model[n - 1] == ' ' || id->model[n - 1] == 0)) n--;
    id->model[n] = 0;
    for (int i = 0; i < n; i++) if ((u8)id->model[i] < 0x20 || (u8)id->model[i] > 0x7E) id->model[i] = '?';
    return total != 0;
}

