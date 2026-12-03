/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef NET_STACK_H
#define NET_STACK_H
#include "arch/i386/cpu/io.h"
#include "drivers/net/nic.h"
#include "net/core/net.h"
#include "net/arp/arp.h"
#include "net/ipv4/ip.h"
#include "net/ipv4/icmp.h"
#include "net/udp/udp.h"
#include "net/udp/dns.h"
#include "net/udp/dhcp.h"
#include "net/tcp/tcp.h"
#include "drivers/serial/serial.h"

/* ============================================================
 * net_stack.h -- the front door. Everything above the NIC drivers
 * (ARP, IP, ICMP, UDP, DHCP, and now TCP) gets wired together here into
 * one coherent stack with exactly two entry points the rest of the
 * kernel needs to know about:
 *
 *   net_stack_init()  -- call once, after a NIC driver has come up
 *   net_stack_poll()  -- call once per main-loop iteration, forever
 *
 * Nothing outside this file needs to know that ARP and IP and UDP and
 * TCP are even separate layers; that's an implementation detail this
 * header is built specifically to hide.
 * ============================================================ */

/* Brings the whole stack up: resets protocol state, registers the
 * built-in UDP listeners, and kicks off DHCP so we get a real address
 * from whatever network we're plugged into (QEMU SLIRP today, a real
 * router's DHCP server tomorrow -- the whole point of doing this
 * instead of hardcoding 10.0.2.15). */
void net_stack_init(void);

/* Call once per main-loop iteration. Drains every frame currently
 * sitting in the NIC's receive buffer (there may be more than one per
 * iteration under load) and hands each to the dispatcher above. */
void net_stack_poll(void);

#endif
