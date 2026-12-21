/* SPDX-License-Identifier: GPL-3.0-only */
/* rtl8139.c -- the definitions of drivers/net/rtl8139.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/net/rtl8139.h"
#include "arch/i386/cpu/io.h"
#include "arch/i386/cpu/delay.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/bus/pci/pci.h"
#include "drivers/net/nic.h"
#include "drivers/serial/serial.h"
#include "kernel/types.h"

static u16 rtl_io_base;

static u32 rtl_rx_offset;     /* our software read pointer into rtl_rx_buf */

static int rtl_tx_next;       /* which of the 4 TX slots to use next, round-robin */

static int rtl8139_send(const u8 *frame, u16 len) {
    if (len > RTL_TX_BUF_LEN) return 0; /* not going to fragment; caller's problem */

    int slot = rtl_tx_next;
    rtl_tx_next = (rtl_tx_next + 1) % RTL_TX_SLOTS;

    /* Ethernet has a 60-byte minimum frame length (64 with the 4-byte
     * FCS the hardware appends); pad short frames with zeros so the
     * card doesn't reject them. */
    u8 *buf = rtl_tx_buf[slot];
    for (u16 i = 0; i < len; i++) buf[i] = frame[i];
    u16 tx_len = len;
    while (tx_len < 60) buf[tx_len++] = 0;

    outl(rtl_io_base + RTL_TSAD0 + (u16)(slot * 4), (u32)(u32)buf);
    /* Writing the length to TSD also kicks off transmission. Bits 0-12
     * are the length; that's all we need to set. */
    outl(rtl_io_base + RTL_TSD0 + (u16)(slot * 4), tx_len);

    /* Poll (briefly, bounded) for TOK on this descriptor so a caller
     * doing several sends in a row doesn't outrun the hardware and
     * stomp a slot that's still in flight. This is a busy-wait like
     * everything else in this kernel, not a real timeout in seconds. */
    u32 tsd = 0;
    (void)MW_WAIT_US(((tsd = inl(rtl_io_base + RTL_TSD0 + (u16)(slot * 4))) & (0x8000u | 0x40000000u)) != 0, 50000);      /* TOK or TABT, within 50 ms (a time limit, not an iteration count: 1.1-alpha-15-y) */
    if (tsd & 0x8000) return 1;                         /* TOK: the card says it went out */
    /* No TOK: the frame did NOT (verifiably) leave. This used to fall out of the loop and return 1
     * anyway, so TCP booked a lost segment as sent. Report the failure; the slot is simply rewritten
     * from scratch the next time the round-robin comes back to it (TSAD+TSD are set per send). */
    serial_puts("[RTL8139] TX not completed, frame reported as failed\n");
    return 0;
}

/* Puts the receiver back into a known state: ring empty, both pointers at the start. Used when the
 * card reports an overflow or the ring contents stop making sense -- the alternative is a NIC that
 * quietly stops delivering packets, which is exactly what a desynced ring looks like from above. */
static void rtl8139_reset_rx(void) {
    outb(rtl_io_base + RTL_CR, RTL_CR_TE);                        /* receiver off (transmitter stays on) */
    rtl_rx_offset = 0;
    outl(rtl_io_base + RTL_RBSTART, (u32)(u32)rtl_rx_buf);
    outw(rtl_io_base + RTL_CAPR, (u16)(0 - 16));                  /* read pointer = 0, minus the usual 16 */
    outl(rtl_io_base + RTL_RCR, 0x0000000F | (1u << 7) | (2u << 11));   /* AB|AM|APM|WRAP, 32KB ring */
    outb(rtl_io_base + RTL_CR, RTL_CR_RE | RTL_CR_TE);
}

static int rtl8139_recv(u8 *out, u16 max_len, u16 *out_len) {
    /* Overflow bits in the (latching) interrupt status: RXOVW (0x10) = ring full, FOVW (0x40) = FIFO
     * overflow. Either way frames were lost AND the card may have stopped; reset the ring. */
    u16 isr = inw(rtl_io_base + RTL_ISR);
    if (isr & 0x0050) {
        outw(rtl_io_base + RTL_ISR, (u16)(isr & 0x0050));
        serial_puts("[RTL8139] rx overflow -- resetting ring\n");
        rtl8139_reset_rx();
        return 0;
    }
    if (inb(rtl_io_base + RTL_CR) & RTL_CR_BUFE) return 0; /* ring is empty */

    /* Each received frame is prefixed by the card with a 4-byte header:
     * u16 status, u16 length (length includes the 4-byte FCS, which we
     * don't want to hand upward). */
    u8 *hdr = rtl_rx_buf + rtl_rx_offset;
    u16 status = (u16)(hdr[0] | (hdr[1] << 8));
    u16 frame_len = (u16)(hdr[2] | (hdr[3] << 8));

    if (!(status & RTL_ISR_ROK) || frame_len < 4 || frame_len > 1518) {
        /* The ring no longer makes sense (software and card pointers disagree). Trusting garbage and
         * walking off into the weeds is the one thing not to do; the old driver returned "nothing"
         * and left the pointer alone, which just meant it stayed wedged forever. Reset instead. */
        serial_puts("[RTL8139] rx ring desync -- resetting\n");
        rtl8139_reset_rx();
        return 0;
    }

    u16 payload_len = (u16)(frame_len - 4); /* drop the FCS */
    u16 copy_len = (payload_len < max_len) ? payload_len : max_len;
    /* contiguous: with the WRAP bit set the card never splits a frame across the ring's end */
    for (u16 i = 0; i < copy_len; i++) out[i] = hdr[4 + i];
    *out_len = copy_len;

    /* Advance past this frame (header + data), round up to a 4-byte boundary (the card does the same
     * internally), and wrap AT THE RING SIZE -- not at the buffer size. (Wrapping at the longer buffer
     * length was this driver's original bug: after the first frame that ran past the end, the
     * software pointer and the card's pointer disagreed for good.) */
    u32 next = rtl_rx_offset + 4 + frame_len;
    next = (next + 3) & ~((u32)3);
    next &= (RTL_RING_SIZE - 1);
    rtl_rx_offset = next;

    /* CAPR wants "read pointer minus 16 bytes" by convention (a quirk of this exact chip). */
    outw(rtl_io_base + RTL_CAPR, (u16)(rtl_rx_offset - 16));
    return 1;
}

int rtl8139_init(void) {
    pci_device_t *dev = pci_find_device(RTL_VENDOR_ID, RTL_DEVICE_ID);
    if (!dev) return 0;

    pci_enable_bus_mastering(dev->bus, dev->slot, dev->func);

    if (!(dev->bar0 & 0x1)) {
        serial_puts("[RTL8139] BAR0 is not I/O-mapped, giving up\n");
        return 0;
    }
    rtl_io_base = (u16)(dev->bar0 & 0xFFFC);

    outb(rtl_io_base + RTL_CONFIG1, 0x00); /* power on */

    outb(rtl_io_base + RTL_CR, RTL_CR_RST); /* software reset */
    if (!MW_WAIT_US(!(inb(rtl_io_base + RTL_CR) & RTL_CR_RST), 100000)) serial_puts("[RTL8139] the card did not finish its reset in 100 ms\n");     /* (the datasheet: about 10 ms at most) */

    rtl_rx_offset = 0;
    rtl_tx_next = 0;
    outl(rtl_io_base + RTL_RBSTART, (u32)(u32)rtl_rx_buf);

    outw(rtl_io_base + RTL_IMR, 0x0000); /* polled, not interrupt-driven */

    /* AB (accept broadcast) | AM (accept multicast) | APM (accept our own
     * unicast) | WRAP -- the standard "just give me everything sane"
     * config used by essentially every hobby driver for this chip. */
    outl(rtl_io_base + RTL_RCR, 0x0000000F | (1u << 7) | (2u << 11));   /* ... and a 32KB receive ring */

    outb(rtl_io_base + RTL_CR, RTL_CR_RE | RTL_CR_TE);

    for (int i = 0; i < 6; i++) nic.mac[i] = inb(rtl_io_base + RTL_IDR0 + i);

    nic.present = 1;
    nic.chip_name = "RTL8139";
    nic.send = rtl8139_send;
    nic.recv = rtl8139_recv;

    serial_puts("[RTL8139] initialized, MAC=");
    for (int i = 0; i < 6; i++) {
        serial_put_hex8(nic.mac[i]);
        if (i < 5) serial_putc(':');
    }
    serial_putc('\n');
    return 1;
}

