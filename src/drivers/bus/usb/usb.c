/* SPDX-License-Identifier: GPL-3.0-only */
/* usb.c -- the definitions of drivers/bus/usb/usb.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "drivers/bus/usb/usb.h"
#include "arch/i386/mm/memmap.h"
#include "kernel/types.h"

usb_hc_t  usb_hcs[MW_USB_HC_MAX];

int       usb_hc_count = 0;

usb_dev_t usb_devs[USB_MAX_DEVS];

/* The scratch buffer every control transfer's data stage goes through: static (so it has a fixed, known address the
 * controller can DMA to) and aligned so it never straddles a page. 256 bytes covers every descriptor we ask for. */
u8 usb_cbuf[USB_CBUF_SIZE] __attribute__((aligned(64)));

u8 usb_mbuf[USB_MBUF_SIZE] __attribute__((aligned(4096)));

u8 usb_cbw[64] __attribute__((aligned(64)));

u8 usb_csw[64] __attribute__((aligned(64)));

/* A millisecond clock built from the PIT: usb_poll() calls it every pass, and the PIT's 16-bit counter wraps every 55 ms,
 * so as long as it is called at least that often the sum is exact (a long stall just makes key repeat late, nothing worse). */
u32 usb_now_ms_v = 0;

u32 usb_now_ticks = 0;

u16 usb_now_last = 0;


u32 usb_bulk_packets(u32 got, u32 len, u32 mps, int in) {
    if (!mps) return 0;
    if (len == 0) return 1;                                          /* a zero-length transfer is one zero-length packet */
    u32 p = (got + mps - 1u) / mps;
    if (in && got < len && got % mps == 0) p++;                      /* ended early on a full packet: the zero-length packet that ended it */
    return p;
}
