/* SPDX-License-Identifier: GPL-3.0-only */
/* net.c -- the definitions of net/core/net.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "net/core/net.h"
#include "kernel/types.h"

/* --- The Internet Checksum: one's-complement sum of 16-bit words, then
 * one's-complement the result. Every protocol above Ethernet reinvents
 * this exact wheel (IP, ICMP, UDP, TCP), presumably because in 1980
 * nobody wanted to `#include` anything either. We at least get to share
 * one implementation across all four.
 *
 * `data` is summed as big-endian 16-bit words starting at an even
 * offset; `len` may be odd (the last byte is padded with zero). This is
 * the raw summing primitive -- callers that need a pseudo-header (UDP,
 * TCP) fold it in via net_checksum_add() before finishing with
 * net_checksum_finish(). --- */
u32 net_checksum_add(u32 sum, const u8 *data, u16 len) {
    while (len > 1) {
        sum += ((u32)data[0] << 8) | data[1];
        data += 2;
        len -= 2;
    }
    if (len == 1) {
        sum += ((u32)data[0] << 8); /* odd trailing byte, high half only */
    }
    return sum;
}

net_config_t net_cfg = { 0, 0, 0, 0, 0 };

/* A coarse "how much time has passed" counter for anything in the
 * network stack that needs to reason about timeouts -- TCP's
 * retransmission timer, mainly. This is *not* wall-clock time (see
 * rtc.h for that); it's just net_stack_tick() being called once per
 * main-loop iteration, same spirit as the GUI's own `tick` variable in
 * kmain() that drives double-click detection. Deliberately kept as its
 * own counter instead of reaching into kmain()'s local `tick` -- the
 * network stack shouldn't need to know the GUI loop's internal variable
 * names, and a loop-iteration counter is honestly all TCP needs here;
 * this kernel isn't calibrating retransmission timeouts to real
 * milliseconds, just giving up on a SYN that's been unanswered for
 * "clearly too many iterations now." */
u32 net_ticks = 0;

