/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef IP_H
#define IP_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "drivers/net/nic.h"
#include "net/core/net.h"
#include "net/arp/arp.h"
#include "drivers/serial/serial.h"

/* ============================================================
 * ip.h -- IPv4: the protocol whose entire job is deciding "does this
 * packet need to leave the building, and if so, to whom do I hand it at
 * the loading dock (i.e. which MAC address)." Everything above this
 * layer (ICMP, UDP, TCP) just wants to say "send these bytes to that IP"
 * and trusts IP to sort out Ethernet framing, fragmentation (we don't --
 * see below), and the checksum arithmetic.
 *
 * No fragmentation, no options, no IPv6 (the "v4" in the filename is a
 * promise, not an oversight). This kernel controls both ends of every
 * connection it dreams up and never needs to send a datagram bigger
 * than one Ethernet frame, so reassembling fragments would be pure
 * ceremony -- code written to satisfy a spec nobody here will ever
 * trigger.
 * ============================================================ */

#define IP_HDR_LEN 20   /* no options, ever -- see above */
#define IP_TTL_DEFAULT 64

/* Parsed view of an incoming IPv4 header -- callers get friendly fields
 * instead of poking offsets by hand every time. */
typedef struct {
    u8  version_ihl;
    u8  proto;
    u16 total_len;
    u32 src_ip;
    u32 dst_ip;
    const u8 *payload;
    u16 payload_len;
} ip_packet_t;

/* Parses an incoming IPv4 header. Returns 1 and fills *pkt on success,
 * 0 if this isn't a well-formed IPv4 header we can use (wrong version,
 * has options we don't parse, truncated, whatever). */
int ip_parse(const u8 *data, u16 len, ip_packet_t *pkt);

/* ARP is asynchronous -- by the time a reply comes back, whoever wanted
 * to send the original packet has long since moved on. Rather than
 * making every single caller of ip_send() implement its own "retry
 * until ARP resolves" logic, we hold exactly one pending packet here
 * and flush it automatically the moment its next-hop resolves. One slot
 * is enough for a single-user hobby OS that isn't trying to blast out a
 * hundred connections at once; a second ip_send() while one is already
 * pending simply overwrites the first (last write wins, same as the
 * ARP cache eviction policy above -- consistency, if nothing else).
 *
 * The payload buffer is capped at 512 bytes, not the full 1566-byte MTU
 * -- ARP misses happen when we're speaking to a *new* neighbor, which in
 * practice means a small ICMP echo, a DHCP negotiation packet, or a
 * short UDP datagram, never a max-size TCP segment (TCP only ever talks
 * to a peer it already ARP-resolved during connection setup). A packet
 * bigger than this still gets sent via ip_send() -- it just skips the
 * queue and relies on the caller to retry, exactly like before this
 * queue existed. Trading "some oversized packets don't auto-flush" for
 * "1KB less BSS eating into the stack's turf" is the right side of that
 * trade on a kernel this size. */
#define IP_PENDING_MAX_PAYLOAD 512
typedef struct {
    int pending;
    u32 dst_ip;
    u8  proto;
    u8  payload[IP_PENDING_MAX_PAYLOAD];
    u16 payload_len;
} ip_pending_t;

extern ip_pending_t ip_pending;

/* Decides who the Ethernet frame's destination MAC should actually be:
 * if dst_ip is on our local subnet, ARP for it directly; otherwise ARP
 * for the gateway and let it worry about the rest of the planet. This
 * one-line decision is the entirety of this kernel's routing table. */
static inline u32 ip_next_hop(u32 dst_ip) {
    if (dst_ip == NET_IP4_BROADCAST) return NET_IP4_BROADCAST;
    if (net_cfg.netmask && (dst_ip & net_cfg.netmask) == (net_cfg.my_ip & net_cfg.netmask)) {
        return dst_ip;               /* same subnet, talk to it directly */
    }
    return net_cfg.gateway_ip;       /* somewhere else -- that's the gateway's problem */
}

/* What ip_send() tells its caller. The old contract was a bare 0/1 where 0 meant BOTH "parked
 * behind an ARP lookup, it will go out in a moment" AND "could not be sent at all", so TCP could not
 * tell a healthy-but-waiting segment from one that was never going anywhere. */
#define IP_SEND_FAILED  0   /* not sent and not queued: no NIC / no address / too big / the NIC refused it */
#define IP_SEND_SENT    1   /* handed to the NIC and the NIC accepted it */
#define IP_SEND_QUEUED  2   /* next hop's MAC unknown: ARP asked, packet parked, ip_flush_pending() will send it */

/* The actual wire-writing half: called only once we already know the
 * destination MAC, no ARP guesswork left to do. Returns IP_SEND_SENT or IP_SEND_FAILED. */
int ip_send_now(u32 dst_ip, u8 proto, const u8 *payload, u16 payload_len, const u8 dst_mac[6]);

/* Sends one IPv4 datagram. `payload` (already fully built, including
 * whatever protocol header ICMP/UDP/TCP put on it) gets an IP header
 * prepended and an Ethernet header prepended to that, then goes straight
 * to the NIC -- *if* we already know the next hop's MAC. If we don't,
 * this fires off an ARP request, stashes the packet in the one-slot
 * pending queue above, and returns immediately; ip_flush_pending() (see
 * below, called from the ARP reply path) finishes the job the instant
 * the MAC resolves. Higher layers no longer need to notice any of this
 * happened -- one ip_send() call is now enough, ARP miss or not.
 *
 * Returns IP_SEND_SENT if the frame made it to the NIC, IP_SEND_QUEUED if it is parked waiting for
 * ARP (it WILL go out unless a newer unresolved send takes the one-packet slot, which TCP's
 * retransmit covers), and IP_SEND_FAILED if it is undeliverable right now: no NIC, no address yet,
 * oversized, too big to park while ARP resolves, or the NIC rejected/timed out. */
int ip_send(u32 dst_ip, u8 proto, const u8 *payload, u16 payload_len);

/* Called from the ARP layer whenever a reply resolves an address --
 * if that address is the one our one pending packet was waiting on,
 * send it now and clear the slot. A single-packet queue means a second
 * unresolved send would have already overwritten the first while it
 * waited (see ip_pending_t above), so there is at most ever one packet
 * to flush here, never a backlog to drain. */
static inline void ip_flush_pending(u32 resolved_ip, const u8 mac[6]) {
    if (!ip_pending.pending) return;
    u32 next_hop = ip_next_hop(ip_pending.dst_ip);
    if (next_hop != resolved_ip) return;

    ip_pending.pending = 0; /* clear first: ip_send_now() must never re-enter this slot */
    ip_send_now(ip_pending.dst_ip, ip_pending.proto, ip_pending.payload, ip_pending.payload_len, mac);
}

#endif
