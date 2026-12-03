/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ARP_H
#define ARP_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "drivers/net/nic.h"
#include "net/core/net.h"
#include "drivers/serial/serial.h"

/* ============================================================
 * arp.h -- the Internet's world's smallest phone book: "I know your IP,
 * what's your MAC?" Every layer above this one (IP, and therefore
 * everything above IP) needs an answer to that question before it can
 * put a single Ethernet frame on the wire, because Ethernet doesn't
 * know what an IP address is and never will.
 *
 * This replaces the one-shot, fire-and-forget net_send_arp_request()
 * over in net_diag.h with an actual table that remembers answers,
 * because asking "who has 10.0.2.2?" fresh before every single packet
 * would be, professionally speaking, unhinged.
 * ============================================================ */

#define ARP_CACHE_SIZE   8      /* a hobby OS talking to a home LAN does
                                 * not need a routing-table-sized ARP
                                 * cache; 8 neighbors is generous */
#define ARP_ENTRY_EMPTY  0
#define ARP_ENTRY_PENDING 1     /* request sent, no reply yet */
#define ARP_ENTRY_RESOLVED 2
/* A who-has that gets no answer must not block that neighbor forever: after this many main-loop ticks
 * the PENDING mark stops counting, so the next ip_send() asks again (a single lost request used to mean
 * "never resolves", since a still-pending entry suppresses new requests). */
#define ARP_PENDING_TIMEOUT_TICKS 2000
typedef struct {
    u32 ip;
    u8  mac[6];
    u8  state;
    u16 age;       /* ticks since last confirmed -- not a real clock,
                     * just a "how stale is this" counter incremented
                     * once per main-loop poll */
} arp_entry_t;

extern arp_entry_t arp_cache[ARP_CACHE_SIZE];
extern int arp_cache_initialized;

/* IP wants to know the instant an address it was waiting on resolves,
 * so it can flush a packet that's been sitting in its one-slot pending
 * queue -- but ip.h is built on top of arp.h, not the other way around,
 * and this file isn't about to start #including its own dependents just
 * to make one function call. A single optional callback, registered by
 * whoever ends up wanting it, sidesteps the circular #include without
 * pretending ARP and IP don't both need to know about each other here. */
typedef void (*arp_resolved_cb_t)(u32 ip, const u8 mac[6]);
extern arp_resolved_cb_t arp_resolved_cb;
static inline void arp_set_resolved_callback(arp_resolved_cb_t cb) { arp_resolved_cb = cb; }

static inline void arp_cache_init(void) {
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        arp_cache[i].state = ARP_ENTRY_EMPTY;
    }
    arp_cache_initialized = 1;
}

/* Looks up an IP in the cache. Returns 1 and fills mac_out if resolved,
 * 0 otherwise (whether that's "never heard of them" or "asked, still
 * waiting" -- callers that care about the difference can check
 * arp_is_pending()). */
static inline int arp_lookup(u32 ip, u8 mac_out[6]) {
    if (!arp_cache_initialized) arp_cache_init();
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (arp_cache[i].state == ARP_ENTRY_RESOLVED && arp_cache[i].ip == ip) {
            for (int j = 0; j < 6; j++) mac_out[j] = arp_cache[i].mac[j];
            return 1;
        }
    }
    return 0;
}

/* Index of the cache slot holding an UNANSWERED request for `ip` (answered or not, however old), or -1.
 * Only such a slot may be turned into a resolved entry by an incoming reply -- that is the whole
 * "we asked, they answered" check. */
static inline int arp_find_pending_slot(u32 ip) {
    if (!arp_cache_initialized) arp_cache_init();
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (arp_cache[i].ip == ip && arp_cache[i].state == ARP_ENTRY_PENDING) return i;
    }
    return -1;
}

/* True while a request for `ip` is out and still within its timeout (see ARP_PENDING_TIMEOUT_TICKS);
 * `age` holds the net_ticks stamp (low 16 bits) of the moment the request went out. */
static inline int arp_is_pending(u32 ip) {
    int i = arp_find_pending_slot(ip);
    if (i < 0) return 0;
    return (u16)((u16)net_ticks - arp_cache[i].age) < ARP_PENDING_TIMEOUT_TICKS;
}

/* Finds a slot to (re)use for `ip`: an existing entry for that IP if one
 * exists, otherwise the first empty slot, otherwise -- since 8 neighbors
 * should never actually fill up on a single-NIC hobby OS -- just stomps
 * slot 0. LRU eviction is a problem for operating systems with more
 * ambition than this one. */
static inline int arp_find_or_alloc_slot(u32 ip) {
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (arp_cache[i].state != ARP_ENTRY_EMPTY && arp_cache[i].ip == ip) return i;
    }
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (arp_cache[i].state == ARP_ENTRY_EMPTY) return i;
    }
    return 0;
}

/* Sends a raw ARP request: "who has target_ip? tell sender_ip (that's
 * me, at my_mac)." Marks the cache entry PENDING so we don't spam the
 * network with duplicate requests while waiting for the reply. */
void arp_send_request(u32 sender_ip, u32 target_ip);

/* Feeds one already-received Ethernet frame to the ARP layer. Returns 1
 * if the frame was ARP and got handled (so the caller's dispatcher knows
 * not to also try feeding it to IP), 0 if it wasn't ARP at all.
 *
 * Handles both directions: someone answering a question we asked
 * (learn it into the cache) and someone asking a question about us
 * (answer it, since staying silent would make us look either dead or
 * rude, and we're neither). */
int arp_handle_frame(const u8 *frame, u16 len);

#endif
