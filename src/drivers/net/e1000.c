/* SPDX-License-Identifier: GPL-3.0-only */
/* e1000.c -- the definitions of drivers/net/e1000.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "kernel/cpu.h"
#include "arch/i386/cpu/delay.h"
#include "drivers/net/e1000.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/bus/pci/pci.h"
#include "drivers/net/nic.h"
#include "drivers/serial/serial.h"
#include "kernel/types.h"

/* The 8254x family models hypervisors present. All share the register map and descriptor format used below:
 *   0x100E  82540EM  QEMU "e1000", VirtualBox "Intel PRO/1000 MT Desktop"
 *   0x100F  82545EM  VMware "e1000", VirtualBox "Intel PRO/1000 MT Server", QEMU "e1000-82545em"
 *   0x1004  82543GC  VirtualBox "Intel PRO/1000 T Server" (not run here: QEMU has no 82543GC model)
 *   0x100C  82544GC  QEMU "e1000-82544gc"
 * (VMware's other adapters -- e1000e/82574L, vmxnet3 -- are different hardware and are not handled.) */
static const u16 e1000_device_ids[] = { 0x100E, 0x100F, 0x1004, 0x100C };

static e1000_rx_desc_t e1000_rx_ring[E1000_NUM_RX_DESC] __attribute__((aligned(16)));

static e1000_tx_desc_t e1000_tx_ring[E1000_NUM_TX_DESC] __attribute__((aligned(16)));

u32 e1000_mmio_base;

static u32 e1000_rx_cur;

static u32 e1000_tx_cur;

static int e1000_send(const u8 *frame, u16 len) {
    if (len > E1000_BUF_LEN) return 0;

    u32 slot = e1000_tx_cur;
    e1000_tx_cur = (e1000_tx_cur + 1) % E1000_NUM_TX_DESC;

    u8 *buf = e1000_tx_buf[slot];
    for (u16 i = 0; i < len; i++) buf[i] = frame[i];
    u16 tx_len = len;
    while (tx_len < 60) buf[tx_len++] = 0; /* Ethernet minimum frame length */

    e1000_tx_ring[slot].addr_lo = (u32)buf;
    e1000_tx_ring[slot].addr_hi = 0;
    e1000_tx_ring[slot].length = tx_len;
    e1000_tx_ring[slot].cso = 0;
    e1000_tx_ring[slot].cmd = E1000_TXD_CMD_EOP | E1000_TXD_CMD_IFCS | E1000_TXD_CMD_RS;
    e1000_tx_ring[slot].status = 0;
    e1000_tx_ring[slot].css = 0;
    e1000_tx_ring[slot].special = 0;

    mw_dma_barrier();   /* the descriptor stores above must all be done before the card is told to look at them */
    e1000_write32(E1000_REG_TDT, (slot + 1) % E1000_NUM_TX_DESC);

    /* Poll (bounded) for the card to mark this descriptor done, same
     * "don't trust a promise, wait for the receipt" approach as the
     * RTL8139 driver's send(). */
    /* volatile: the NIC writes this byte behind the compiler's back. Read through a plain lvalue, the compiler reuses the `status = 0` it stored a few lines up and never looks again -- the old loop
     * could NEVER see DD, always burned all its iterations, and only "worked" because it returned success regardless. 1.1-alpha-15-y: a time limit (50 ms: a frame is on the wire in microseconds)
     * instead of 200000 reads, which is a quarter of a second on one machine and 5 ms on another. */
    if (MW_WAIT_US(*(volatile u8 *)&e1000_tx_ring[slot].status & E1000_TXD_STAT_DD, 50000)) return 1;   /* descriptor done: it went out */
    /* No DD bit: not (verifiably) transmitted. Used to return success regardless, so the layers above
     * recorded a lost frame as sent. The descriptor is rebuilt from scratch on its next use. */
    serial_puts("[E1000] TX not completed, frame reported as failed\n");
    return 0;
}

static int e1000_recv(u8 *out, u16 max_len, u16 *out_len) {
    e1000_rx_desc_t *d = &e1000_rx_ring[e1000_rx_cur];
    if (!(d->status & E1000_RXD_STAT_DD)) return 0; /* nothing new */

    u16 copy_len = (d->length < max_len) ? d->length : max_len;
    u8 *src = e1000_rx_buf[e1000_rx_cur];
    for (u16 i = 0; i < copy_len; i++) out[i] = src[i];
    *out_len = copy_len;

    /* Hand this descriptor back to the hardware: clear its status and
     * move the tail pointer up to (once again) include it in the ring
     * the card is allowed to write into. */
    d->status = 0;
    e1000_write32(E1000_REG_RDT, e1000_rx_cur);
    e1000_rx_cur = (e1000_rx_cur + 1) % E1000_NUM_RX_DESC;
    return 1;
}

int e1000_init(void) {
    pci_device_t *dev = 0;
    for (unsigned i = 0; i < sizeof e1000_device_ids / sizeof e1000_device_ids[0] && !dev; i++)
        dev = pci_find_device(E1000_VENDOR_ID, e1000_device_ids[i]);
    if (!dev) return 0;

    pci_enable_bus_mastering(dev->bus, dev->slot, dev->func);

    /* BAR0 here is memory-mapped: bit 0 clear means memory space (as
     * opposed to the RTL8139's I/O-space BAR0, which has bit 0 set).
     * Bits 1-3 describe address width/prefetchability, not part of the
     * base address, so mask off the low 4 bits regardless of their
     * value to recover the actual physical base. */
    if (dev->bar0 & 0x1) {
        serial_puts("[e1000] BAR0 is I/O-mapped, not memory-mapped -- unexpected, giving up\n");
        return 0;
    }
    e1000_mmio_base = dev->bar0 & 0xFFFFFFF0u;

    /* Full reset, then wait it out. There's no documented "reset done"
     * bit to poll on this family the way RTL8139 has one -- Intel's own
     * driver just waits ~1us minimum and re-reads CTRL, which will no
     * longer show the RST bit set once the card's internal reset
     * sequence completes. A bounded busy-wait loop covers this the same
     * way the rest of this kernel waits on hardware. */
    e1000_write32(E1000_REG_CTRL, e1000_read32(E1000_REG_CTRL) | E1000_CTRL_RST);
    delay_ms(5);                                  /* the 8254x manual: the reset takes effect within a millisecond or so; Linux waits 5 ms before touching the card again */
    if (!MW_WAIT_US(!(e1000_read32(E1000_REG_CTRL) & E1000_CTRL_RST), 100000)) serial_puts("[E1000] the card did not finish its reset in 100 ms\n");

    /* Disable every interrupt source -- polled driver, same philosophy
     * as RTL8139's. Reading ICR afterward clears any latched causes
     * left over from before the reset. */
    e1000_write32(E1000_REG_IMC, 0xFFFFFFFFu);
    (void)e1000_read32(E1000_REG_ICR);

    e1000_write32(E1000_REG_CTRL, e1000_read32(E1000_REG_CTRL) | E1000_CTRL_SLU);

    /* ---- RX ring ---- */
    e1000_rx_cur = 0;
    for (int i = 0; i < E1000_NUM_RX_DESC; i++) {
        e1000_rx_ring[i].addr_lo = (u32)e1000_rx_buf[i];
        e1000_rx_ring[i].addr_hi = 0;
        e1000_rx_ring[i].status = 0;
    }
    e1000_write32(E1000_REG_RDBAL, (u32)e1000_rx_ring);
    e1000_write32(E1000_REG_RDBAH, 0);
    e1000_write32(E1000_REG_RDLEN, E1000_NUM_RX_DESC * sizeof(e1000_rx_desc_t));
    e1000_write32(E1000_REG_RDH, 0);
    /* RDT = last index -> hands the hardware every descriptor except the
     * one right after RDH, the standard "leave one gap" ring convention
     * so head and tail are never ambiguously equal-and-full vs
     * equal-and-empty. */
    e1000_write32(E1000_REG_RDT, E1000_NUM_RX_DESC - 1);
    e1000_write32(E1000_REG_RCTL,
        E1000_RCTL_EN | E1000_RCTL_UPE | E1000_RCTL_BAM | E1000_RCTL_SECRC | E1000_RCTL_BSIZE_2048);

    /* ---- TX ring ---- */
    e1000_tx_cur = 0;
    for (int i = 0; i < E1000_NUM_TX_DESC; i++) {
        e1000_tx_ring[i].addr_lo = (u32)e1000_tx_buf[i];
        e1000_tx_ring[i].addr_hi = 0;
        e1000_tx_ring[i].status = E1000_TXD_STAT_DD; /* mark all slots "already done"/free to use */
    }
    e1000_write32(E1000_REG_TDBAL, (u32)e1000_tx_ring);
    e1000_write32(E1000_REG_TDBAH, 0);
    e1000_write32(E1000_REG_TDLEN, E1000_NUM_TX_DESC * sizeof(e1000_tx_desc_t));
    e1000_write32(E1000_REG_TDH, 0);
    e1000_write32(E1000_REG_TDT, 0);
    e1000_write32(E1000_REG_TCTL,
        E1000_TCTL_EN | E1000_TCTL_PSP
        | (0x0Fu << E1000_TCTL_CT_SHIFT)      /* collision threshold, per Intel's recommended default */
        | (0x40u << E1000_TCTL_COLD_SHIFT));  /* collision distance, full-duplex default */
    e1000_write32(E1000_REG_TIPG, 0x0060200A); /* Intel-recommended IPG timings for full duplex */

    /* QEMU's e1000 model pre-programs RAL0/RAH0 with the MAC it assigned
     * (same convention RTL8139 uses for its IDR registers) -- reading
     * those directly is simpler and just as correct as bit-banging an
     * EEPROM read for a card that already has the answer sitting in a
     * register. RAH0 bit 31 is "address valid"; we trust it's set since
     * QEMU always sets it, but there's nothing useful to do if it isn't
     * anyway. */
    u32 ral = e1000_read32(E1000_REG_RAL0);
    u32 rah = e1000_read32(E1000_REG_RAH0);
    nic.mac[0] = (u8)(ral & 0xFF);
    nic.mac[1] = (u8)((ral >> 8) & 0xFF);
    nic.mac[2] = (u8)((ral >> 16) & 0xFF);
    nic.mac[3] = (u8)((ral >> 24) & 0xFF);
    nic.mac[4] = (u8)(rah & 0xFF);
    nic.mac[5] = (u8)((rah >> 8) & 0xFF);

    nic.present = 1;
    nic.chip_name = "e1000";
    nic.send = e1000_send;
    nic.recv = e1000_recv;

    serial_puts("[e1000] initialized, MAC=");
    for (int i = 0; i < 6; i++) {
        serial_put_hex8(nic.mac[i]);
        if (i < 5) serial_putc(':');
    }
    serial_putc('\n');
    return 1;
}

