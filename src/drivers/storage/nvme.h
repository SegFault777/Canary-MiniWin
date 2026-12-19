/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef NVME_H
#define NVME_H
#include "kernel/cpu.h"
#include "drivers/storage/ahci.h"
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "drivers/serial/serial.h"
#include "drivers/bus/pci/pci.h"
#include "arch/i386/mm/memmap.h"

/* nvme.h -- NVM Express SSDs (PCI class 01:08:02): what every recent laptop and desktop boots from, what VMware 17 gives a
 * new virtual machine by default, and what QEMU's `-device nvme` and VirtualBox's NVMe controller present.
 *
 * The recipe from the NVMe 1.x spec: disable the controller, hand it an admin submission/completion queue pair (plain
 * arrays in RAM, addressed by the bus address of their first byte), enable it, ask it who it is (Identify controller, then
 * Identify namespace 1), and create one I/O queue pair with two admin commands. After that a sector is a 64-byte command
 * in the submission queue, a doorbell write, and a 16-byte completion whose "phase" bit flips every lap round the queue.
 *
 * Polled (interrupts masked), one command in flight, one 512-byte block per command through a 4 KB bounce page (so a
 * data pointer is just PRP1: no PRP lists), a Flush after every write. Namespace 1 only; namespaces formatted with a
 * block size other than 512 bytes are skipped (with a line on serial), and sizes are capped at 2^28 - 1 sectors like
 * the other buses. Written from the NVMe base spec and run against QEMU's `nvme` device; not yet on VMware,
 * VirtualBox or a real SSD. (Real machines also have to boot MiniWin in the first place: that needs a legacy/CSM BIOS,
 * the kernel being loaded through INT 13h.) */

/* The drivers fill DMA structures with ordinary stores and then ring a doorbell with a volatile access (and read results back
 * the same way round): the compiler must not reorder the two, so each hand-off is bracketed with a compiler barrier. x86 itself
 * keeps stores and loads in order for this purpose. */
#ifndef MW_BARRIER
#define MW_BARRIER() mw_dma_barrier()
#endif

#define NVME_MAX_CTRL  ((int)MW_NVME_CTRLS)
#define NVME_MAX_DEVS  4
#define NVME_QDEPTH    16
typedef struct {
    volatile u8 *regs;
    u32 stride;               /* doorbell stride in bytes (4 << CAP.DSTRD) */
    u8 *dma;                  /* this controller's six 4 KB pages */
    u16 asq_tail, acq_head, isq_tail, icq_head;
    u8  acq_phase, icq_phase;
    u16 cid;
} nvme_ctrl_t;
typedef struct { u8 ctrl; u32 nsid; u32 sectors; char model[41]; } nvme_dev_t;

extern nvme_dev_t nvme_devs[NVME_MAX_DEVS];
extern int nvme_dev_count;

/* controller registers */
#define NVME_CAP    0x00
#define NVME_INTMS  0x0C
#define NVME_CC     0x14
#define NVME_CSTS   0x1C
#define NVME_AQA    0x24
#define NVME_ASQ    0x28
#define NVME_ACQ    0x30
#define NVME_DB     0x1000
#define NVME_POLL   4000000u

/* the six pages */
#define NVME_PG_ASQ 0x0000u
#define NVME_PG_ACQ 0x1000u
#define NVME_PG_ISQ 0x2000u
#define NVME_PG_ICQ 0x3000u
#define NVME_PG_ID  0x4000u       /* Identify data */
#define NVME_PG_BUF 0x5000u       /* one sector of bounce */

static inline u32 nvme_rd(const nvme_ctrl_t *c, u32 off) { return *(volatile u32 *)(c->regs + off); }
static inline void nvme_wr(const nvme_ctrl_t *c, u32 off, u32 v) { *(volatile u32 *)(c->regs + off) = v; }

static inline int nvme_wait_rdy(const nvme_ctrl_t *c, u32 want) {
    for (u32 i = 0; i < NVME_POLL * 4u; i++) {
        u32 st = nvme_rd(c, NVME_CSTS);
        if (st & 2u) return 0;                          /* CFS: controller fatal status */
        if ((st & 1u) == want) return 1;
    }
    return 0;
}

int nvme_rw(int i, u32 lba, void *buf, int write);
static inline int nvme_read(int i, u32 lba, void *buf) { return nvme_rw(i, lba, buf, 0) || nvme_rw(i, lba, buf, 0); }
static inline int nvme_write(int i, u32 lba, const void *buf) { return nvme_rw(i, lba, (void *)buf, 1); }

/* Finds NVMe controllers (class 01:08:02), brings each up and registers namespace 1. Safe to call twice. pci_scan() first. */
void nvme_init(void);

#endif
