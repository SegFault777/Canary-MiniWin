/* SPDX-License-Identifier: GPL-3.0-only */
/* arp.c -- the definitions of net/arp/arp.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "net/arp/arp.h"
#include "arch/i386/cpu/io.h"
#include "drivers/net/nic.h"
#include "drivers/serial/serial.h"
#include "kernel/types.h"
#include "net/core/net.h"

arp_entry_t arp_cache[ARP_CACHE_SIZE];

int arp_cache_initialized = 0;

arp_resolved_cb_t arp_resolved_cb = 0;

/* Sends a raw ARP request: "who has target_ip? tell sender_ip (that's
 * me, at my_mac)." Marks the cache entry PENDING so we don't spam the
 * network with duplicate requests while waiting for the reply. */
void arp_send_request(u32 sender_ip, u32 target_ip) {
    if (!nic.present) return;
    if (!arp_cache_initialized) arp_cache_init();

    u8 f[42];
    for (int i = 0; i < 6; i++) f[i] = 0xFF;              /* dst: broadcast, everyone gets to ignore this */
    for (int i = 0; i < 6; i++) f[6 + i] = nic.mac[i];    /* src: us */
    net_put16_be(&f[12], ETHERTYPE_ARP);

    net_put16_be(&f[14], 1);        /* hardware type: Ethernet */
    net_put16_be(&f[16], ETHERTYPE_IPV4);
    f[18] = 6;                      /* hardware addr len */
    f[19] = 4;                      /* protocol addr len */
    net_put16_be(&f[20], 1);        /* opcode: request */
    for (int i = 0; i < 6; i++) f[22 + i] = nic.mac[i];
    net_put32_be(&f[28], sender_ip);
    for (int i = 0; i < 6; i++) f[32 + i] = 0;            /* target MAC: that's the whole question */
    net_put32_be(&f[38], target_ip);

    int slot = arp_find_or_alloc_slot(target_ip);
    arp_cache[slot].ip = target_ip;
    arp_cache[slot].state = ARP_ENTRY_PENDING;
    arp_cache[slot].age = (u16)net_ticks;   /* request timestamp: see arp_is_pending() */

    serial_puts("[ARP] who-has ");
    net_log_ip(target_ip);
    serial_puts("? sent\n");
    nic.send(f, sizeof(f));
}

/* Sends an ARP reply, i.e. answering someone else's "who-has" -- polite
 * network citizenship demands this even though nothing downstream of us
 * has asked anyone to talk to us yet. */
static inline void arp_send_reply(u32 my_ip, const u8 requester_mac[6], u32 requester_ip) {
    if (!nic.present) return;
    u8 f[42];
    for (int i = 0; i < 6; i++) f[i] = requester_mac[i];  /* dst: whoever asked */
    for (int i = 0; i < 6; i++) f[6 + i] = nic.mac[i];
    net_put16_be(&f[12], ETHERTYPE_ARP);

    net_put16_be(&f[14], 1);
    net_put16_be(&f[16], ETHERTYPE_IPV4);
    f[18] = 6;
    f[19] = 4;
    net_put16_be(&f[20], 2);        /* opcode: reply */
    for (int i = 0; i < 6; i++) f[22 + i] = nic.mac[i];
    net_put32_be(&f[28], my_ip);
    for (int i = 0; i < 6; i++) f[32 + i] = requester_mac[i];
    net_put32_be(&f[38], requester_ip);

    nic.send(f, sizeof(f));
}

/* Feeds one already-received Ethernet frame to the ARP layer. Returns 1
 * if the frame was ARP and got handled (so the caller's dispatcher knows
 * not to also try feeding it to IP), 0 if it wasn't ARP at all.
 *
 * Handles both directions: someone answering a question we asked
 * (learn it into the cache) and someone asking a question about us
 * (answer it, since staying silent would make us look either dead or
 * rude, and we're neither). */
int arp_handle_frame(const u8 *frame, u16 len) {
    if (len < 42) return 0;
    u16 ethertype = net_get16_be(&frame[12]);
    if (ethertype != ETHERTYPE_ARP) return 0;
    if (!arp_cache_initialized) arp_cache_init();

    /* From here on the frame IS ARP (return 1 = "handled, don't offer it to IP"), but whether it
     * changes anything is decided by the checks below. The old code trusted every field and learned the
     * sender's IP->MAC mapping from any ARP packet whatsoever -- a request, a reply nobody asked for, a
     * "gratuitous" announcement -- which is exactly how ARP spoofing redirects a victim's traffic. */
    if (net_get16_be(&frame[14]) != 1 || net_get16_be(&frame[16]) != ETHERTYPE_IPV4 ||
        frame[18] != 6 || frame[19] != 4) return 1;                    /* not Ethernet/IPv4 ARP */

    u16 opcode = net_get16_be(&frame[20]);
    if (opcode != 1 && opcode != 2) return 1;
    u8 sender_mac[6];
    for (int i = 0; i < 6; i++) sender_mac[i] = frame[22 + i];
    u32 sender_ip = net_get32_be(&frame[28]);
    u32 target_ip = net_get32_be(&frame[38]);

    if (sender_ip == 0 || sender_ip == NET_IP4_BROADCAST) return 1;   /* nobody lives at those addresses */
    if (sender_mac[0] & 1) return 1;                                  /* a multicast/broadcast MAC is never a host */
    for (int i = 0; i < 6; i++) if (frame[6 + i] != sender_mac[i]) return 1;   /* Ethernet source != ARP sender: forged or confused */
    if (net_cfg.ready && sender_ip == net_cfg.my_ip) {               /* someone claims OUR address */
        serial_puts("[ARP] ignoring a packet that claims our own IP\n");
        return 1;
    }

    if (opcode == 2) {
        /* A reply is believed only if (a) it is addressed to us -- target IP and MAC are ours -- and
         * (b) it answers a question we actually have outstanding for that very IP. Unsolicited replies
         * (including gratuitous ones) are ignored: they can neither create nor change an entry. */
        if (target_ip != net_cfg.my_ip) return 1;
        for (int i = 0; i < 6; i++) if (frame[32 + i] != nic.mac[i]) return 1;
        int slot = arp_find_pending_slot(sender_ip);
        if (slot < 0) return 1;
        arp_cache[slot].ip = sender_ip;
        for (int i = 0; i < 6; i++) arp_cache[slot].mac[i] = sender_mac[i];
        arp_cache[slot].state = ARP_ENTRY_RESOLVED;
        arp_cache[slot].age = 0;

        serial_puts("[ARP] ");
        net_log_ip(sender_ip);
        serial_puts(" is at ");
        for (int i = 0; i < 6; i++) {
            serial_put_hex8(sender_mac[i]);
            if (i < 5) serial_putc(':');
        }
        serial_putc('\n');
        if (arp_resolved_cb) arp_resolved_cb(sender_ip, sender_mac);
    } else if (net_cfg.ready && target_ip == net_cfg.my_ip) {
        /* Someone asks who-has US -- answer (the reply is built from the request's own sender fields,
         * no cache entry needed for that). Also remember the asker, but conservatively: a NEW entry only
         * in a genuinely free slot, a refresh only if the MAC is the same one we already have. A request
         * is exactly what a spoofer sends, so it must never rewrite a mapping we hold -- a differing MAC
         * for a known IP is a conflict, logged and ignored. */
        int existing = -1, empty = -1;
        for (int i = 0; i < ARP_CACHE_SIZE; i++) {
            if (arp_cache[i].state == ARP_ENTRY_EMPTY) { if (empty < 0) empty = i; }
            else if (arp_cache[i].ip == sender_ip) existing = i;
        }
        if (existing >= 0) {
            int same = 1;
            for (int i = 0; i < 6; i++) if (arp_cache[existing].mac[i] != sender_mac[i]) same = 0;
            if (arp_cache[existing].state == ARP_ENTRY_RESOLVED && !same) {
                serial_puts("[ARP] conflicting MAC for a known IP ignored: ");
                net_log_ip(sender_ip);
                serial_putc('\n');
            }
        } else if (empty >= 0) {
            arp_cache[empty].ip = sender_ip;
            for (int i = 0; i < 6; i++) arp_cache[empty].mac[i] = sender_mac[i];
            arp_cache[empty].state = ARP_ENTRY_RESOLVED;
            arp_cache[empty].age = 0;
        }
        serial_puts("[ARP] replying to who-has-us from ");
        net_log_ip(sender_ip);
        serial_putc('\n');
        arp_send_reply(net_cfg.my_ip, sender_mac, sender_ip);
    }
    return 1;
}

