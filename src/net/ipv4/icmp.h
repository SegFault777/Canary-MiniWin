/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ICMP_H
#define ICMP_H
#include "arch/i386/cpu/io.h"
#include "net/core/net.h"
#include "net/ipv4/ip.h"
#include "drivers/serial/serial.h"

/* ============================================================
 * icmp.h -- ICMP, or: the entire discipline of network troubleshooting
 * reduced to "are you there? ...yes." Type 8 (echo request) goes out,
 * type 0 (echo reply) comes back, and somehow this two-message protocol
 * from 1981 is still how literally everyone's first "is the network
 * stack alive" test works, including this one's.
 *
 * We implement exactly two message types: sending echo requests (so
 * this OS can ping something) and replying to echo requests (so
 * something else can ping this OS). Destination-unreachable, time-
 * exceeded, redirects, and the rest of ICMP's extensive catalog of bad
 * news are left for a kernel with more to say.
 * ============================================================ */

#define ICMP_HDR_LEN 8
#define ICMP_TYPE_ECHO_REPLY   0
#define ICMP_TYPE_ECHO_REQUEST 8

/* Called by the IP dispatcher for every incoming datagram whose
 * protocol field says ICMP. Handles echo request (reply to it) and logs
 * echo reply (proof our own pings are landing); anything else in ICMP's
 * type space is acknowledged in the log and otherwise ignored. */
void icmp_handle_packet(const ip_packet_t *ip);

#endif
