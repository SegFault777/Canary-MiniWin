/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef E1000_H
#define E1000_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/bus/pci/pci.h"
#include "drivers/serial/serial.h"
#include "drivers/net/nic.h"

/* ============================================================
 * Intel e1000 (82540EM) driver -- QEMU's other extremely common default
 * NIC, and a genuinely different programming model from the RTL8139:
 * no port I/O at all, just a block of memory-mapped registers (BAR0)
 * and two descriptor rings (RX, TX) that the card walks on its own via
 * DMA. Since this kernel runs with paging disabled (flat, identity-
 * mapped 32-bit protected mode -- see src/arch/i386/boot/boot.asm), a physical
 * address and a plain C pointer are the same number, so MMIO here is
 * just "dereference a volatile pointer at the right offset." No
 * separate memory-mapping step is needed the way a paged kernel would
 * require.
 *
 * Registers/descriptor layouts below match Intel's public 8254x
 * software developer's manual; this is the same chip (and largely the
 * same register map) as the real 82540EM, 82545EM, etc. QEMU's "e1000"
 * device model emulates the 82540EM specifically.
 * ============================================================ */

#define E1000_VENDOR_ID 0x8086

/* Register byte offsets from the MMIO base (BAR0). */
#define E1000_REG_CTRL    0x0000
#define E1000_REG_STATUS  0x0008
#define E1000_REG_EERD    0x0014
#define E1000_REG_ICR     0x00C0
#define E1000_REG_IMS     0x00D0
#define E1000_REG_IMC     0x00D8
#define E1000_REG_RCTL    0x0100
#define E1000_REG_TCTL    0x0400
#define E1000_REG_TIPG    0x0410
#define E1000_REG_RDBAL   0x2800
#define E1000_REG_RDBAH   0x2804
#define E1000_REG_RDLEN   0x2808
#define E1000_REG_RDH     0x2810
#define E1000_REG_RDT     0x2818
#define E1000_REG_TDBAL   0x3800
#define E1000_REG_TDBAH   0x3804
#define E1000_REG_TDLEN   0x3808
#define E1000_REG_TDH     0x3810
#define E1000_REG_TDT     0x3818
#define E1000_REG_RAL0    0x5400
#define E1000_REG_RAH0    0x5404

#define E1000_CTRL_RST    (1u << 26)
#define E1000_CTRL_SLU    (1u << 6)   /* Set Link Up */

#define E1000_RCTL_EN     (1u << 1)
#define E1000_RCTL_UPE    (1u << 3)   /* unicast promiscuous -- accept our own unicast even if RAL/RAH lookup is fussy */
#define E1000_RCTL_BAM    (1u << 15)  /* broadcast accept */
#define E1000_RCTL_SECRC  (1u << 26)  /* strip Ethernet CRC before handing us the frame */
#define E1000_RCTL_BSIZE_2048 0       /* bits 17:16 = 00 with BSEX=0 -> 2048-byte buffers */

#define E1000_TCTL_EN     (1u << 1)
#define E1000_TCTL_PSP    (1u << 3)
#define E1000_TCTL_CT_SHIFT   4
#define E1000_TCTL_COLD_SHIFT 12

#define E1000_TXD_CMD_EOP  0x01
#define E1000_TXD_CMD_IFCS 0x02
#define E1000_TXD_CMD_RS   0x08
#define E1000_TXD_STAT_DD  0x01

#define E1000_RXD_STAT_DD  0x01
#define E1000_RXD_STAT_EOP 0x02

typedef struct {
    u32 addr_lo;
    u32 addr_hi;   /* always 0 -- this kernel is 32-bit, physical addresses fit in addr_lo alone */
    u16 length;
    u16 checksum;
    u8  status;
    u8  errors;
    u16 special;
} __attribute__((packed)) e1000_rx_desc_t;

typedef struct {
    u32 addr_lo;
    u32 addr_hi;
    u16 length;
    u8  cso;
    u8  cmd;
    u8  status;
    u8  css;
    u16 special;
} __attribute__((packed)) e1000_tx_desc_t;

#define E1000_NUM_RX_DESC 32
#define E1000_NUM_TX_DESC 8
#define E1000_BUF_LEN     2048

/* The packet buffers live in the net arena (src/arch/i386/mm/memmap.h), not .bss: 80KB of
 * DMA buffers was the single biggest thing in .bss, and once the trust store grew
 * the low-memory image no longer had room for it. Paging is off, so the arena's
 * physical addresses are directly usable both as pointers and as DMA targets.
 * The macros keep the old `e1000_rx_buf[i]` spelling working unchanged. */
typedef u8 e1000_buf_row_t[E1000_BUF_LEN];
#define e1000_rx_buf ((e1000_buf_row_t *)MW_E1000_RX_ADDR)
#define e1000_tx_buf ((e1000_buf_row_t *)MW_E1000_TX_ADDR)
typedef char e1000_assert_rx_fits[(E1000_NUM_RX_DESC * E1000_BUF_LEN <= MW_E1000_RX_SIZE) ? 1 : -1];
typedef char e1000_assert_tx_fits[(E1000_NUM_TX_DESC * E1000_BUF_LEN <= MW_E1000_TX_SIZE) ? 1 : -1];

extern u32 e1000_mmio_base;

static inline void e1000_write32(u32 offset, u32 value) {
    *(volatile u32 *)(e1000_mmio_base + offset) = value;
}
static inline u32 e1000_read32(u32 offset) {
    return *(volatile u32 *)(e1000_mmio_base + offset);
}

int e1000_init(void);

#endif
