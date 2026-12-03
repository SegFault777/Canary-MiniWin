/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef UDP_H
#define UDP_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "net/core/net.h"
#include "net/ipv4/ip.h"
#include "drivers/serial/serial.h"

/* ============================================================
 * udp.h -- UDP: IP's checksum with a port number stapled on. The entire
 * appeal of this protocol is that it promises you almost nothing
 * (no ordering, no retransmission, no connection setup) and therefore
 * needs almost no code to implement. DHCP lives here. So would DNS, if
 * this kernel ever grows a resolver.
 *
 * Callers register interest in a local port with udp_listen(); incoming
 * datagrams for a registered port get handed to that port's callback.
 * One listener per port, because nothing on this single-user hobby OS
 * needs two things fighting over the same socket.
 * ============================================================ */

#define UDP_HDR_LEN 8
#define UDP_MAX_LISTENERS 6   /* DHCP client, DNS, QUIC, and room to spare */

typedef void (*udp_handler_t)(u32 src_ip, u16 src_port, const u8 *data, u16 len);

typedef struct {
    u16 port;
    udp_handler_t handler;
    int active;
} udp_listener_t;

extern udp_listener_t udp_listeners[UDP_MAX_LISTENERS];
extern int udp_listeners_initialized;

static inline void udp_init(void) {
    for (int i = 0; i < UDP_MAX_LISTENERS; i++) udp_listeners[i].active = 0;
    udp_listeners_initialized = 1;
}

/* Registers `handler` to be called for every UDP datagram arriving on
 * `port`. Returns 1 on success, 0 if the listener table is full (which,
 * with 4 slots and this kernel's needs, would be a surprising day). */
int udp_listen(u16 port, udp_handler_t handler);

/* Builds and sends one UDP datagram. UDP's checksum is technically
 * optional over IPv4 (unlike IPv6, where skipping it is a protocol
 * violation), but "technically optional" is how corrupted packets sail
 * through undetected, so we compute it properly every time -- pseudo-
 * header and all. */
int udp_send(u32 src_ip, u16 src_port, u32 dst_ip, u16 dst_port,
                            const u8 *payload, u16 payload_len);

/* Called by the IP dispatcher for every incoming datagram whose
 * protocol field says UDP. Looks up a listener for the destination
 * port and hands it the payload; datagrams for ports nobody registered
 * are quietly dropped, same as any real UDP/IP stack would do (there's
 * no one home, no point complaining about it). */
void udp_handle_packet(const ip_packet_t *ip);

#endif
