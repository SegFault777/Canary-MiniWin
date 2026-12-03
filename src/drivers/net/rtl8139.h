/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef RTL8139_H
#define RTL8139_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/bus/pci/pci.h"
#include "drivers/serial/serial.h"
#include "drivers/net/nic.h"

/* ============================================================
 * Realtek RTL8139 driver -- the single most-documented, most-cloned
 * NIC in hobby-OS history, and for good reason: it's entirely
 * port-I/O-addressed (no MMIO, no BAR mapping headaches), the receive
 * path is one contiguous ring buffer the card DMAs into on its own, and
 * transmit is four fire-and-forget descriptor slots. No interrupts are
 * used here -- everything is polled from the kernel's existing main
 * loop, same as the mouse and keyboard already are.
 * ============================================================ */

#define RTL_VENDOR_ID 0x10EC
#define RTL_DEVICE_ID 0x8139

/* Register offsets from the I/O base (BAR0 with the low "I/O space" bit
 * masked off). */
#define RTL_IDR0     0x00   /* MAC address, 6 bytes */
#define RTL_TSD0     0x10   /* transmit status, descriptor 0 (TSD1-3 follow, 4 bytes apart) */
#define RTL_TSAD0    0x20   /* transmit start address, descriptor 0 (physical) */
#define RTL_RBSTART  0x30   /* receive ring buffer start address (physical) */
#define RTL_CR       0x37   /* command register */
#define RTL_CAPR     0x38   /* current address of packet read (software's RX pointer, minus 0x10 fudge) */
#define RTL_IMR      0x3C   /* interrupt mask -- left mostly zeroed, we poll instead */
#define RTL_ISR      0x3E   /* interrupt status -- also used for polling: bits latch even with IMR=0 */
#define RTL_TCR      0x40
#define RTL_RCR      0x44
#define RTL_CONFIG1  0x52

#define RTL_CR_RST   0x10
#define RTL_CR_RE    0x08
#define RTL_CR_TE    0x04
#define RTL_CR_BUFE  0x01   /* RX buffer empty */

#define RTL_ISR_ROK  0x0001
#define RTL_ISR_TOK  0x0004

/* The receive ring. The chip's ring size is chosen by RCR bits 12:11 (RBLEN): 00 = 8KB, 01 = 16KB,
 * 10 = 32KB, 11 = 64KB, each "+16 bytes". We use 32KB, for two reasons:
 *   1. Burst absorption. A server answers a request with a whole TCP window of back-to-back full-size
 *      frames, and this driver is polled once per main-loop pass, which can be tens of milliseconds
 *      apart. An 8KB ring holds about FIVE full frames -- the rest of a 10-segment burst fell off the
 *      end. 32KB holds everything we allow in flight (tcp.h caps the advertised window at 20KB, which
 *      is about 15 full frames = ~22KB on the wire).
 *   2. NOT 64KB: with the WRAP bit set, a frame that STARTS inside the ring is written contiguously
 *      past the ring's end (that is what lets software read it in one piece). QEMU's emulation -- and
 *      the chip's documentation is vague on this -- does NOT do that in 64KB mode: it splits the frame
 *      at the end of the ring instead. A first version of this driver used 64KB and quietly corrupted
 *      the first frame to straddle the end (seen as a TLS record failing authentication ~64KB into a
 *      download). 32KB is Linux's default and works everywhere.
 * RTL_RING_SIZE is where the CARD wraps its write pointer; the buffer is longer than that
 * (RTL_RX_BUF_LEN) to hold the contiguous overrun of one maximum-size frame. */
#define RTL_RING_SIZE   32768u
#define RTL_RX_BUF_LEN  (RTL_RING_SIZE + 16 + 1536)
/* Buffers live in the net arena (src/arch/i386/mm/memmap.h) -- see e1000.h for why. */
#define rtl_rx_buf ((u8 *)MW_RTL_RX_ADDR)
typedef char rtl_assert_rx_fits[(RTL_RX_BUF_LEN <= MW_RTL_RX_SIZE) ? 1 : -1];

#define RTL_TX_SLOTS 4
#define RTL_TX_BUF_LEN 1536
typedef u8 rtl_tx_row_t[RTL_TX_BUF_LEN];
#define rtl_tx_buf ((rtl_tx_row_t *)MW_RTL_TX_ADDR)
typedef char rtl_assert_tx_fits[(RTL_TX_SLOTS * RTL_TX_BUF_LEN <= MW_RTL_TX_SIZE) ? 1 : -1];

int rtl8139_init(void);

#endif
