/* SPDX-License-Identifier: GPL-3.0-only */
/* ip.c -- the definitions of net/ipv4/ip.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "net/ipv4/ip.h"
#include "arch/i386/cpu/io.h"
#include "drivers/net/nic.h"
#include "kernel/types.h"
#include "net/arp/arp.h"
#include "net/core/net.h"

/* Builds one IPv4 header directly into `out` (must have >= IP_HDR_LEN
 * bytes). Does NOT touch the payload that follows -- caller writes that
 * in separately, then this function's checksum pass covers only the
 * 20-byte header, exactly per spec (the payload gets its own checksum
 * story in ICMP/UDP/TCP, each of which folds in a pseudo-header --
 * that's their problem, not IP's). */
static inline void ip_build_header(u8 *out, u32 src_ip, u32 dst_ip, u8 proto, u16 payload_len) {
    out[0] = 0x45;                              /* version 4, IHL 5 (x4 = 20 bytes, no options) */
    out[1] = 0x00;                              /* DSCP/ECN: we have no opinion on traffic priority */
    net_put16_be(&out[2], (u16)(IP_HDR_LEN + payload_len));
    net_put16_be(&out[4], 0);                   /* identification: fine at 0, we never fragment
                                                  * so nothing ever needs to match fragments back up */
    net_put16_be(&out[6], 0x4000);              /* flags=DF (don't fragment), frag offset=0 --
                                                  * we're promising the network we'll never make it
                                                  * fragment us, and then never giving it a reason to */
    out[8] = IP_TTL_DEFAULT;
    out[9] = proto;
    net_put16_be(&out[10], 0);                  /* checksum: zeroed before computing, as tradition demands */
    net_put32_be(&out[12], src_ip);
    net_put32_be(&out[16], dst_ip);

    u16 csum = net_checksum(out, IP_HDR_LEN);
    net_put16_be(&out[10], csum);
}

/* Parses an incoming IPv4 header. Returns 1 and fills *pkt on success,
 * 0 if this isn't a well-formed IPv4 header we can use (wrong version,
 * has options we don't parse, truncated, whatever). */
int ip_parse(const u8 *data, u16 len, ip_packet_t *pkt) {
    if (len < IP_HDR_LEN) return 0;
    if ((data[0] >> 4) != 4) return 0;          /* not IPv4 -- not our problem */
    u8 ihl_words = data[0] & 0x0F;
    u16 ihl_bytes = (u16)(ihl_words * 4);
    if (ihl_bytes < IP_HDR_LEN || ihl_bytes > len) return 0;
    /* The header checksum: summing the whole header INCLUDING the checksum field must come out to
     * all-ones (net_checksum() == 0). A header mangled on the wire -- or forged by someone who
     * didn't bother -- used to be believed. (Frames that arrive with this wrong are dropped here, so
     * every protocol above -- ICMP, UDP/DHCP/DNS, TCP -- only ever sees headers that verified.) */
    if (net_checksum(data, ihl_bytes) != 0) return 0;

    pkt->version_ihl = data[0];
    pkt->proto = data[9];
    pkt->total_len = net_get16_be(&data[2]);
    pkt->src_ip = net_get32_be(&data[12]);
    pkt->dst_ip = net_get32_be(&data[16]);

    /* Options (if ihl_bytes > 20) are skipped, not parsed -- we don't
     * originate them and don't need to honor anyone else's. The payload
     * starts right after however many header bytes there actually are. */
    if (pkt->total_len < ihl_bytes || pkt->total_len > len) return 0;
    pkt->payload = data + ihl_bytes;
    pkt->payload_len = (u16)(pkt->total_len - ihl_bytes);
    return 1;
}

ip_pending_t ip_pending = { 0, 0, 0, {0}, 0 };

/* The actual wire-writing half: called only once we already know the
 * destination MAC, no ARP guesswork left to do. Returns IP_SEND_SENT or IP_SEND_FAILED. */
int ip_send_now(u32 dst_ip, u8 proto, const u8 *payload, u16 payload_len, const u8 dst_mac[6]) {
    u8 frame[NET_BUF_SIZE];
    for (int i = 0; i < 6; i++) frame[i] = dst_mac[i];
    for (int i = 0; i < 6; i++) frame[6 + i] = nic.mac[i];
    net_put16_be(&frame[12], ETHERTYPE_IPV4);

    ip_build_header(&frame[14], net_cfg.my_ip, dst_ip, proto, payload_len);
    for (u16 i = 0; i < payload_len; i++) frame[14 + IP_HDR_LEN + i] = payload[i];

    u16 total = (u16)(ETH_HDR_LEN + IP_HDR_LEN + payload_len);
    return nic.send(frame, total) ? IP_SEND_SENT : IP_SEND_FAILED;   /* normalize: a driver's "1" is SENT, anything else FAILED */
}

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
int ip_send(u32 dst_ip, u8 proto, const u8 *payload, u16 payload_len) {
    /* Normally we refuse to send anything until DHCP has handed us a
     * real identity -- but DHCP itself has to send its DISCOVER (and
     * REQUEST) *before* that's true, from 0.0.0.0, straight to the
     * broadcast address. That's the one deliberate exception: no
     * address yet is fine as long as the destination is broadcast,
     * because broadcast is the only address a nobody is allowed to
     * shout at. */
    if (!nic.present) return IP_SEND_FAILED;
    if (!net_cfg.ready && dst_ip != NET_IP4_BROADCAST) return IP_SEND_FAILED;
    if (payload_len > ETH_MTU - IP_HDR_LEN) return IP_SEND_FAILED; /* no fragmentation, see file header */

    u32 next_hop = ip_next_hop(dst_ip);
    u8 dst_mac[6];

    if (next_hop == NET_IP4_BROADCAST) {
        for (int i = 0; i < 6; i++) dst_mac[i] = 0xFF;
        return ip_send_now(dst_ip, proto, payload, payload_len, dst_mac);
    }
    if (arp_lookup(next_hop, dst_mac)) {
        return ip_send_now(dst_ip, proto, payload, payload_len, dst_mac);
    }

    /* Unresolved -- ask ARP, park the packet, come back to it later.
     * The parking spot is smaller than the MTU (see IP_PENDING_MAX_PAYLOAD
     * above); a packet too big to fit there still gets ARP requested but
     * not queued, falling back to "caller retries" -- which in practice
     * only ever affects a jumbo packet aimed at a neighbor we've never
     * spoken to yet, not anything this kernel actually sends today. */
    if (!arp_is_pending(next_hop)) arp_send_request(net_cfg.my_ip, next_hop);
    if (payload_len <= IP_PENDING_MAX_PAYLOAD) {
        ip_pending.pending = 1;
        ip_pending.dst_ip = dst_ip;
        ip_pending.proto = proto;
        for (u16 i = 0; i < payload_len; i++) ip_pending.payload[i] = payload[i];
        ip_pending.payload_len = payload_len;
        return IP_SEND_QUEUED;
    }
    return IP_SEND_FAILED;   /* too big to park: ARP was requested, the caller must retry (TCP does) */
}

