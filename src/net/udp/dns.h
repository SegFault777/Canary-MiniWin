/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DNS_H
#define DNS_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "net/core/net.h"
#include "net/udp/udp.h"
#include "drivers/serial/serial.h"
#include "net/core/netclock.h"

/* ============================================================
 * dns.h -- DNS, or: the phone book that finally lets this kernel type
 * "pypi.org" instead of memorizing 151.101.192.223 and hoping the CDN
 * never rebalances. One query type only (A records -- IPv4 addresses),
 * one outstanding query at a time (same single-instance philosophy as
 * arp.h's cache, tcp.h's connection, and http.h's client -- this kernel
 * does one thing at a time, on purpose), sent to whichever DNS server
 * DHCP told us about.
 *
 * No caching, no CNAME-chasing beyond what the server resolves for us
 * on its own (most public resolvers happily flatten a CNAME chain down
 * to the final A record in one answer, which is the only case this
 * client actually needs to handle), no AAAA/IPv6, no retry on timeout
 * -- a lost query just times out and reports failure, same as this
 * kernel's DHCP client already does for its own UDP exchange. A real
 * resolver library this is not; a resolver that turns one hostname into
 * one IPv4 address, reliably, on a network that isn't actively hostile,
 * it is.
 * ============================================================ */

#define DNS_SERVER_PORT 53
#define DNS_CLIENT_PORT 53000   /* fixed, not really "ephemeral" --
                                 * there's only ever one query in flight,
                                 * so there's nothing for it to collide
                                 * with */
#define DNS_TYPE_A   1
#define DNS_TYPE_CNAME 5
#define DNS_CLASS_IN 1
/* TIMEOUTS ARE IN REAL TIME, not loop iterations. The original gave up after 4000 "ticks" -- but a
 * tick is one pass of the main loop, whose speed depends entirely on the machine: ~45 passes/second
 * under software-emulated QEMU (so 4000 ticks was a generous ~90 seconds there), but thousands per
 * second under hardware-accelerated QEMU/VirtualBox/real hardware (so the same 4000 ticks became
 * ~1-4 seconds, and a host resolver with a cold cache could easily take longer -- "DNS Lookup
 * Failed" on a perfectly working network). Each attempt now waits DNS_ATTEMPT_SECONDS of RTC time,
 * and a lookup makes up to DNS_MAX_ATTEMPTS attempts. The RTC has one-second resolution, so a
 * "3 second" wait really fires 2-3 seconds in. DNS_TICK_BACKSTOP covers a machine whose RTC isn't
 * ticking at all, so a lookup can still never hang forever. */
#define DNS_ATTEMPT_SECONDS 3
#define DNS_MAX_ATTEMPTS    4
#define DNS_TICK_BACKSTOP   200000u
#define DNS_MAX_NAME 128

typedef enum {
    DNS_IDLE = 0,
    DNS_QUERYING,
    DNS_RESOLVED,
    DNS_FAILED,
} dns_state_t;

typedef struct {
    dns_state_t state;
    u16 query_id;
    u32 query_tick;
    u32 result_ip;
    u32 query_wall;                 /* RTC seconds-of-day when the current attempt was sent */
    u32 servers[DNS_MAX_ATTEMPTS];  /* who each attempt is sent to */
    int attempt;                    /* 0-based index of the attempt in flight */
    int nattempts;                  /* how many attempts this lookup will make (<= DNS_MAX_ATTEMPTS) */
    char fail[96];                  /* WHY the lookup failed, in words -- shown on the page */
    char hostname[DNS_MAX_NAME];   /* kept purely so a timeout/response
                                    * can be logged with a human-readable
                                    * "for hostname X" instead of just an
                                    * opaque transaction id */
} dns_client_t;

extern dns_client_t dns_client;

/* Case-insensitive name comparison (DNS names are), tolerating one trailing dot on either side. */
static inline int dns_name_eq(const char *a, const char *b) {
    for (;;) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 32);
        if ((ca == 0 || (ca == '.' && a[1] == 0)) && (cb == 0 || (cb == '.' && b[1] == 0))) return 1;
        if (ca != cb) return 0;
        a++; b++;
    }
}

static inline u32 dns_wall_seconds(void) { return net_wall_seconds(); }

static inline void dns_fail_append(const char *text) {
    u32 n = 0; while (dns_client.fail[n]) n++;
    for (u32 i = 0; text[i] && n + 1 < sizeof(dns_client.fail); i++) dns_client.fail[n++] = text[i];
    dns_client.fail[n] = 0;
}

/* This attempt didn't work out (no reply, or a server-side error): move on to the next server, or give
 * up with `why` as the reason if there are none left. */
void dns_next_attempt_or_fail(const char *why);

/* Starts looking up `host` (e.g. "pypi.org"). The server list: the DHCP-supplied DNS server (twice -- a
 * lost UDP packet or a slow first ARP exchange is the usual reason a first query goes unanswered),
 * then the default gateway (home routers commonly forward DNS), then 8.8.8.8 as a last resort. Overwrites
 * any lookup already in flight (single-slot, like everything else in this stack). */
void dns_resolve(const char *host);

/* UDP listener callback for port DNS_CLIENT_PORT -- parses a response,
 * walks past the (echoed) question section, then scans the answer
 * records for the first A/IN one and takes its address. Any record
 * that isn't a 4-byte A/IN answer (a CNAME, an AAAA, whatever) is
 * skipped over by its own RDLENGTH rather than assumed-away, so a
 * response that leads with a CNAME before the real A record still
 * resolves correctly. */
void dns_handle_reply(u32 src_ip, u16 src_port, const u8 *data, u16 len);

/* Registers the real UDP listener -- called once from net_stack_init(),
 * same timing as dhcp_start() registering port 68. Separate from
 * dns_resolve() itself so a query can be re-fired without re-registering
 * a listener that's already there. */
static inline void dns_init(void) {
    dns_client.state = DNS_IDLE;
    udp_listen(DNS_CLIENT_PORT, dns_handle_reply);
}

/* Call once per main-loop iteration while a query is outstanding (same
 * poll()-style contract as tcp_poll_retransmit()). Flips a query that's
 * waited too long without a reply from QUERYING to FAILED -- there is
 * deliberately no retry, matching this kernel's DHCP client's own
 * "one shot, trust the network" stance. */
static inline void dns_poll(void) {
    if (dns_client.state != DNS_QUERYING) return;
    u32 now = dns_wall_seconds();
    u32 waited = (now + 86400u - dns_client.query_wall) % 86400u;   /* RTC seconds, safe across midnight */
    if (waited >= DNS_ATTEMPT_SECONDS || net_ticks - dns_client.query_tick > DNS_TICK_BACKSTOP) {
        serial_puts("[DNS] no reply within the time limit\n");
        dns_next_attempt_or_fail("No reply from the DNS server.");
    }
}

#endif
