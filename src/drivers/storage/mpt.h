/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MPT_H
#define MPT_H
#include "kernel/cpu.h"
#include "drivers/storage/ahci.h"
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "drivers/serial/serial.h"
#include "drivers/bus/pci/pci.h"
#include "arch/i386/mm/memmap.h"

/* mpt.h -- SCSI disks behind an LSI "Fusion-MPT" controller. That one protocol (Message Passing Interface 1.x) is what
 * VMware's "LSI Logic" (parallel SCSI, PCI 1000:0030) and "LSI Logic SAS" (1000:0054) adapters, VirtualBox's "LsiLogic" /
 * "LsiLogic SAS" controllers and QEMU's `-device mptsas1068` all present, and what the real SCSI/SAS 1030/1064/1068 chips
 * speak. (VMware's BusLogic, its Paravirtual adapter, virtio-scsi and the NCR/Symbios 53C8xx are different hardware: not
 * handled.)
 *
 * The recipe is the one every MPT driver follows: reset the IOC to READY; send IOC Facts, IOC Init and Port Enable through
 * the "doorbell" register (a 16-bit-at-a-time handshake that works before the IOC has any host memory to use); then
 * post SCSI I/O requests as 128-byte frames in host RAM, and collect completions from the reply FIFO. A request that
 * succeeds comes back as a bare "context reply"; anything else comes back as an "address reply" -- a frame the IOC
 * wrote into one of the reply buffers we donated, which has to be handed back.
 *
 * Polled (all interrupts masked), one request at a time, one 512-byte sector per I/O through a bounce buffer. Disks are
 * found by probing SCSI target ids 0-15 at LUN 0 with INQUIRY + READ CAPACITY(10) (so: direct-access devices with
 * 512-byte blocks, capped at 2^28 - 1 sectors like the rest of the storage layer). Written against the MPI 1.5 message
 * layouts and run against QEMU's mptsas1068; not yet run on VMware, VirtualBox or real controllers. */

/* The drivers fill DMA structures with ordinary stores and then ring a doorbell with a volatile access (and read results back
 * the same way round): the compiler must not reorder the two, so each hand-off is bracketed with a compiler barrier. x86 itself
 * keeps stores and loads in order for this purpose. */
#ifndef MW_BARRIER
#define MW_BARRIER() mw_dma_barrier()
#endif

#define MPT_MAX_CTRL  ((int)MW_MPT_CTRLS)
#define MPT_MAX_DEVS  8
#define MPT_PROBE_IDS 16
typedef struct {
    volatile u8 *mm;       /* memory-mapped registers (BAR1), or 0 */
    u16 io;                /* port-I/O registers (BAR0) when there is no usable BAR1 */
    u8  max_devices;
    u8 *dma;               /* this controller's 4 KB slice of the storage DMA area */
} mpt_ctrl_t;
typedef struct { u8 ctrl; u8 target; u32 sectors; char model[41]; } mpt_dev_t;

extern mpt_dev_t mpt_devs[MPT_MAX_DEVS];
extern int mpt_dev_count;

/* registers */
#define MPT_DOORBELL   0x00
#define MPT_WRSEQ      0x04
#define MPT_DIAG       0x08
#define MPT_INTSTAT    0x30
#define MPT_INTMASK    0x34
#define MPT_REQ_FIFO   0x40
#define MPT_REPLY_FIFO 0x44          /* read: reply post FIFO, write: reply free FIFO */
#define MPT_STATE_RESET 0x0u
#define MPT_STATE_READY 0x1u
#define MPT_STATE_OPER  0x2u
#define MPT_STATE_FAULT 0x4u
#define MPT_HIS_DOORBELL 0x00000001u /* IOC -> host: doorbell interrupt */
#define MPT_HIS_SYS2IOC  0x80000000u /* host -> IOC doorbell word not consumed yet */
#define MPT_POLL 3000000u

static inline u32 mpt_rd(const mpt_ctrl_t *c, u32 off) { return c->mm ? *(volatile u32 *)(c->mm + off) : inl((u16)(c->io + off)); }
static inline void mpt_wr(const mpt_ctrl_t *c, u32 off, u32 v) { if (c->mm) *(volatile u32 *)(c->mm + off) = v; else outl((u16)(c->io + off), v); }
static inline u32 mpt_state(const mpt_ctrl_t *c) { return mpt_rd(c, MPT_DOORBELL) >> 28; }

static inline int mpt_wait_int(const mpt_ctrl_t *c) { for (u32 i = 0; i < MPT_POLL; i++) if (mpt_rd(c, MPT_INTSTAT) & MPT_HIS_DOORBELL) return 1; return 0; }
static inline int mpt_wait_ack(const mpt_ctrl_t *c) { for (u32 i = 0; i < MPT_POLL; i++) if (!(mpt_rd(c, MPT_INTSTAT) & MPT_HIS_SYS2IOC)) return 1; return 0; }
static inline int mpt_wait_state(const mpt_ctrl_t *c, u32 want) { for (u32 i = 0; i < MPT_POLL * 2u; i++) if (mpt_state(c) == want) return 1; return 0; }

/* ---- this controller's DMA slice: request frame, sense buffer, reply frames, bounce buffer ---- */
#define MPT_OFF_REQ     0x000u     /* one 128-byte request frame */
#define MPT_OFF_SENSE   0x080u     /* 32 bytes */
#define MPT_OFF_REPLY   0x100u     /* MPT_NREPLY frames of 128 bytes */
#define MPT_NREPLY      8
#define MPT_OFF_BOUNCE  0x800u     /* 512 bytes (INQUIRY / READ CAPACITY / one sector) */

int mpt_read(int i, u32 lba, void *buf);

int mpt_write(int i, u32 lba, const void *buf);

/* Finds the controllers (PCI vendor 1000, the MPT 1.x device ids), brings each up and registers every direct-access
 * disk with 512-byte blocks. Safe to call twice. pci_scan() must have run. */
void mpt_init(void);

#endif
