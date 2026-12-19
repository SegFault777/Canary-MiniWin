/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef AHCI_H
#define AHCI_H
#include "kernel/cpu.h"
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "drivers/serial/serial.h"
#include "drivers/bus/pci/pci.h"
#include "arch/i386/mm/memmap.h"

/* ahci.h -- SATA disks behind an AHCI controller ("SATA in native mode"): the way every modern PC, VirtualBox
 * ("SATA controller"), VMware ("SATA") and QEMU's q35/ich9-ahci present a hard disk. The legacy ATA ports of ata.h
 * cannot see these disks at all, which used to mean MiniWin booted (the BIOS reads the disk for us) and then found
 * no storage whatsoever.
 *
 * What this driver is: polled (no interrupts), one command at a time, one 512-byte sector per command, 48-bit LBA
 * DMA through a bounce sector (so callers' buffers need no alignment), a cache flush after every write (fs.h's
 * crash-safe journal assumes a write that returned 1 is on the platter). What it deliberately is not: NCQ, port
 * multipliers, hot plug, ATAPI, 4K-native disks (refused, with a line on the serial port).
 *
 * The HBA is found by PCI class 01:06:01 and driven through its ABAR (BAR5, memory-mapped). The BIOS has been using
 * it -- INT 13h read this kernel off the disk -- so ports may be running with the BIOS's own command lists in
 * BIOS memory: each port is stopped, pointed at OUR DMA area (memmap.h MW_AHCI_DMA_ADDR) and restarted, after the
 * BIOS/OS ownership hand-off the spec asks for. */

/* The drivers fill DMA structures with ordinary stores and then ring a doorbell with a volatile access (and read results back
 * the same way round): the compiler must not reorder the two, so each hand-off is bracketed with a compiler barrier. x86 itself
 * keeps stores and loads in order for this purpose. */
#ifndef MW_BARRIER
#define MW_BARRIER() mw_dma_barrier()
#endif

#define AHCI_MAX_DEVS  ((int)MW_AHCI_DEVS)
typedef struct {
    volatile u8 *hba;      /* the controller's register block (ABAR) */
    u8  port;
    u32 sectors;           /* usable sectors, capped at 2^28 - 1 like the rest of the storage layer */
    char model[41];
} ahci_dev_t;
extern ahci_dev_t ahci_devs[AHCI_MAX_DEVS];
extern int ahci_dev_count;

/* HBA registers (offsets from ABAR) */
#define AHCI_CAP    0x00
#define AHCI_GHC    0x04
#define AHCI_PI     0x0C
#define AHCI_CAP2   0x24
#define AHCI_BOHC   0x28
#define AHCI_GHC_AE 0x80000000u
#define AHCI_GHC_IE 0x00000002u
/* port registers (offsets from ABAR + 0x100 + 0x80 * port) */
#define AHCI_P_CLB   0x00
#define AHCI_P_CLBU  0x04
#define AHCI_P_FB    0x08
#define AHCI_P_FBU   0x0C
#define AHCI_P_IS    0x10
#define AHCI_P_IE    0x14
#define AHCI_P_CMD   0x18
#define AHCI_P_TFD   0x20
#define AHCI_P_SIG   0x24
#define AHCI_P_SSTS  0x28
#define AHCI_P_SERR  0x30
#define AHCI_P_CI    0x38
#define AHCI_CMD_ST   0x00000001u
#define AHCI_CMD_CLO  0x00000008u
#define AHCI_CMD_FRE  0x00000010u
#define AHCI_CMD_FR   0x00004000u
#define AHCI_CMD_CR   0x00008000u
#define AHCI_TFD_BUSY 0x00000088u         /* BSY | DRQ */
#define AHCI_TFD_ERR  0x00000001u
#define AHCI_IS_FATAL 0x78000000u         /* HBFS HBDS IFS INFS: the controller or link broke */
#define AHCI_IS_TFES  0x40000000u         /* task file error: the drive said no */
#define AHCI_SIG_ATA  0x00000101u         /* a plain SATA disk (ATAPI is 0xEB140101, port multiplier 0x96690101) */
#define AHCI_POLL     1000000u            /* register reads before a wait gives up (each is an MMIO access: ~1us in a VM) */

static inline u32 ahci_rd(volatile u8 *base, u32 off) { return *(volatile u32 *)(base + off); }
static inline void ahci_wr(volatile u8 *base, u32 off, u32 v) { *(volatile u32 *)(base + off) = v; }
static inline volatile u8 *ahci_port(volatile u8 *hba, u8 port) { return hba + 0x100 + 0x80u * port; }

/* Waits until (reg & mask) == want. 1 = got there, 0 = the poll budget ran out. */
static inline int ahci_wait(volatile u8 *base, u32 off, u32 mask, u32 want) {
    for (u32 i = 0; i < AHCI_POLL; i++) if ((ahci_rd(base, off) & mask) == want) return 1;
    return 0;
}

/* Each device's slice of the DMA area. */
static inline u8 *ahci_dma(int i) { return (u8 *)(MW_AHCI_DMA_ADDR + (u32)i * MW_AHCI_DEV_STRIDE); }
#define AHCI_OFF_FIS    0x400u
#define AHCI_OFF_TABLE  0x500u
#define AHCI_OFF_BOUNCE 0x600u

/* Stops the port's command engine and FIS receiver. 1 = stopped. */
static inline int ahci_port_stop(volatile u8 *p) {
    ahci_wr(p, AHCI_P_CMD, ahci_rd(p, AHCI_P_CMD) & ~(AHCI_CMD_ST | AHCI_CMD_FRE));
    return ahci_wait(p, AHCI_P_CMD, AHCI_CMD_CR | AHCI_CMD_FR, 0);
}

/* One command through slot 0. `data` = the bounce sector (or 0 for a command without data). 1 = completed cleanly. */
int ahci_run(int i, u8 command, u32 lba, int write, int with_data);

int ahci_read(int i, u32 lba, void *buf);

static inline int ahci_write(int i, u32 lba, const void *buf) {
    if (i < 0 || i >= ahci_dev_count) return 0;
    u8 *dst = ahci_dma(i) + AHCI_OFF_BOUNCE; const u8 *s = (const u8 *)buf;
    for (int k = 0; k < 512; k++) dst[k] = s[k];
    if (!ahci_run(i, 0x35, lba, 1, 1)) return 0;                 /* WRITE DMA EXT */
    return ahci_run(i, 0xEA, 0, 0, 0);                           /* FLUSH CACHE EXT: the sector is on the platter, not in the drive's cache */
}

/* Finds every AHCI controller on the PCI bus, takes it over from the BIOS and registers each attached SATA disk.
 * Safe to call twice (the second call does nothing). pci_scan() must have run. */
void ahci_init(void);

#endif
