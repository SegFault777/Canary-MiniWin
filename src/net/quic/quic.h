/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef QUIC_H
#define QUIC_H
#include "kernel/types.h"
#include "security/crypto/aes.h"
#include "security/crypto/ecc.h"
#include "security/crypto/hmac_sha256.h"
#include "arch/i386/cpu/io.h"
#include "net/core/net.h"
#include "net/udp/udp.h"
#include "net/tls/tls.h"
#include "drivers/serial/serial.h"
#include "net/core/netclock.h"
#ifndef QUIC_NOW_PACKED
#include "drivers/timer/rtc.h"
/* The certificate date check needs the wall clock at the moment a datagram is handled -- which can be before the first quic_poll() of a
 * connection -- so it is read here, not remembered from the last poll. (The host test defines its own.) */
static inline u64 quic_now_packed(void) {
    rtc_time_t t; rtc_read(&t);
    return tls_pack_datetime((u32)t.year, (u32)t.month, (u32)t.day, (u32)t.hour, (u32)t.minute, (u32)t.second);
}
#define QUIC_NOW_PACKED() quic_now_packed()
#endif

/* ============================================================
 * quic.h -- a QUIC version 1 CLIENT (RFC 9000 transport, RFC 9001 TLS, RFC 9002 loss recovery, subset).
 *
 * QUIC is TLS 1.3 + a reliable, multiplexed, encrypted transport on top of UDP. The security comes from src/net/tls/tls.h, run in
 * "QUIC mode": its handshake messages travel in CRYPTO frames instead of TLS records, its traffic secrets become the packet
 * protection keys, and the server's certificate chain, CertificateVerify and Finished are verified exactly as for HTTPS (the same
 * trusted-root store, the same hostname check). Nothing is sent in the clear except the Initial packets, which are protected with
 * keys anyone can derive (that is by design -- they only carry the ClientHello / ServerHello).
 *
 * What is here: Initial / Handshake / 1-RTT packet protection (AES-128-GCM, AES-128 header protection), packet number spaces,
 * ACK generation and processing, PTO retransmission, CRYPTO and STREAM reassembly, the transport-parameter checks of RFC 9000 7.3
 * (original_destination_connection_id, initial_source_connection_id), stream and connection flow-control limits, PATH_CHALLENGE
 * answers, peer-initiated key updates, CONNECTION_CLOSE in both directions.
 *
 * What is NOT here (a request/response client that opens ONE connection per page does not need it, and each is a clean failure,
 * never a silent misbehaviour): Retry and Version Negotiation (the attempt fails with QF_RETRY / QF_VERSION and https.h falls back
 * to TLS over TCP), 0-RTT and session resumption, connection migration, congestion control and pacing (the client sends a few
 * hundred bytes; the SERVER's sender is the one that needs a congestion controller), ECN, DPLPMTUD (datagrams are 1252 bytes at
 * most), more than one request stream. Only TLS_AES_128_GCM_SHA256 is offered (RFC 9001 requires it, every QUIC server has it).
 *
 * Time: the only clock this kernel has with seconds is the CMOS RTC, so timers here are coarse (1 s). The first PTO is 1 s and
 * doubles; with no authenticated packet from the server at all after QUIC_FIRST_RX_MS the attempt is abandoned so the browser can
 * fall back to TCP quickly on a network that blocks UDP.
 * ============================================================ */

#ifndef QUIC_RAW_MS
#define QUIC_RAW_MS()   (net_wall_seconds() * 1000u)
#define QUIC_RAW_WRAP   86400000u
#endif
#ifndef QUIC_RAW_WRAP
#define QUIC_RAW_WRAP   0xFFFFFFFFu
#endif
#define QUIC_FIRST_RX_MS     4000u     /* no packet from the server at all by then: UDP is probably blocked */
#define QUIC_HANDSHAKE_MS   15000u
#define QUIC_IDLE_MS        30000u
#define QUIC_PTO_MAX_COUNT  6

#define QUIC_VERSION_1      1u
#define QUIC_MAX_DGRAM      1252u
#define QUIC_MIN_INITIAL    1200u
#define QUIC_CID_LEN        8u
#define QUIC_NREC           24
#define QUIC_NACKR          8
#define QUIC_RASM_R         8
#define QUIC_UNI_SLOTS      8
#define QUIC_UNI_CAP        0x1000u     /* flow-control credit we give each server-initiated unidirectional stream */
#define QUIC_RX_MAX_DATA    0x400000u   /* connection-level credit we advertise (4 MB; we count frame bytes, so retransmits over-count) */
#define QUIC_S0_CAP         0x50000u    /* the request stream's receive buffer: 320 KB, also its advertised credit */
#define QUIC_LOCAL_PORT     41443

#define QUIC_LVL_INITIAL 0
#define QUIC_LVL_HS      1
#define QUIC_LVL_APP     2

/* transport error codes (RFC 9000 20.1) */
#define QERR_NO_ERROR            0x00u
#define QERR_INTERNAL            0x01u
#define QERR_FLOW_CONTROL        0x03u
#define QERR_STREAM_LIMIT        0x04u
#define QERR_STREAM_STATE        0x05u
#define QERR_FINAL_SIZE          0x06u
#define QERR_FRAME_ENCODING      0x07u
#define QERR_TRANSPORT_PARAMETER 0x08u
#define QERR_PROTOCOL_VIOLATION  0x0Au
#define QERR_CRYPTO_BASE         0x100u   /* + the TLS alert description */

/* The memory behind the big buffers (the net arena in the kernel, plain arrays in the host test). Offsets are laid end to end. */
#ifndef QUIC_ARENA
#define QUIC_ARENA ((u8 *)MW_QUIC_ADDR)
#endif
#define QUIC_OFF_S0      0x00000u   /* request stream receive buffer       QUIC_S0_CAP */
#define QUIC_OFF_CRX_I   0x50000u   /* CRYPTO receive, Initial             4 KB  */
#define QUIC_OFF_CRX_H   0x51000u   /* CRYPTO receive, Handshake           32 KB (a certificate chain) */
#define QUIC_OFF_CRX_A   0x59000u   /* CRYPTO receive, 1-RTT               8 KB (NewSessionTicket) */
#define QUIC_OFF_UNI     0x5B000u   /* 8 x QUIC_UNI_CAP: server unidirectional streams */
#define QUIC_OFF_CTX_I   0x63000u   /* CRYPTO send, Initial: ClientHello (twice after a HelloRetryRequest) 4 KB */
#define QUIC_OFF_CTX_H   0x64000u   /* CRYPTO send, Handshake: client Finished  4 KB */
#define QUIC_OFF_CTX_A   0x65000u   /* CRYPTO send, 1-RTT                  1 KB */
#define QUIC_OFF_TXS_C   0x65400u   /* control stream send buffer          1 KB */
#define QUIC_OFF_TXS_R   0x65800u   /* request stream send buffer          6 KB */
#define QUIC_ARENA_USED  0x67000u
#define QUIC_TXS_R_CAP   0x1800u

typedef enum { QUIC_IDLE = 0, QUIC_HANDSHAKE, QUIC_CONNECTED, QUIC_CLOSED, QUIC_FAILED } quic_state_t;
typedef enum {
    QF_NONE = 0, QF_NO_RESPONSE, QF_TIMEOUT, QF_TLS, QF_PEER_CLOSE, QF_PROTOCOL, QF_VERSION, QF_RETRY, QF_PARAMS,
    QF_INTERNAL, QF_STREAM_RESET, QF_OVERFLOW
} quic_fail_t;

/* ------------------------------------------------------------------ variable-length integers (RFC 9000 16) */
static inline u32 quic_vi_len(u64 v) { return v < 64 ? 1u : v < 16384 ? 2u : v < 0x40000000ull ? 4u : 8u; }
static inline u32 quic_put_vi(u8 *p, u64 v) {
    if (v < 64) { p[0] = (u8)v; return 1; }
    if (v < 16384) { p[0] = (u8)(0x40 | (v >> 8)); p[1] = (u8)v; return 2; }
    if (v < 0x40000000ull) { p[0] = (u8)(0x80 | (v >> 24)); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; return 4; }
    p[0] = (u8)(0xC0 | (v >> 56)); for (int i = 1; i < 8; i++) p[i] = (u8)(v >> (56 - 8 * i));
    return 8;
}
/* Reads one; returns the bytes used, or 0 if [p, end) is too short. */
static inline u32 quic_get_vi(const u8 *p, const u8 *end, u64 *v) {
    if (p >= end) return 0;
    u32 l = 1u << (p[0] >> 6);
    if ((u32)(end - p) < l) return 0;
    u64 x = p[0] & 0x3F;
    for (u32 i = 1; i < l; i++) x = (x << 8) | p[i];
    *v = x;
    return l;
}

/* ------------------------------------------------------------------ stream / CRYPTO reassembly */
typedef struct {
    u8 *buf; u32 cap;
    u32 contig;                      /* bytes 0..contig-1 have all arrived */
    u32 n; u32 rs[QUIC_RASM_R], re[QUIC_RASM_R];   /* received ranges beyond contig, [rs, re) */
    u8 fin; u32 fin_off;             /* the final size, once a FIN frame told us */
} quic_rasm_t;

static inline void quic_rasm_init(quic_rasm_t *r, u8 *buf, u32 cap) {
    r->buf = buf; r->cap = cap; r->contig = 0; r->n = 0; r->fin = 0; r->fin_off = 0;
}

/* ------------------------------------------------------------------ packet protection keys */
typedef struct {
    aes_ctx_t aead, hp;
    u8 iv[12];
    u8 secret[32];
    u8 valid;
} quic_dir_t;

/* HKDF-Expand-Label (RFC 8446 7.1) with SHA-256 and an empty context, for outputs of at most one hash block. */
void quic_expand_label(u8 *out, u32 olen, const u8 secret[32], const char *label);
/* secret -> AEAD key + IV + header-protection key (RFC 9001 5.1) */
static inline void quic_dir_set(quic_dir_t *d, const u8 secret[32]) {
    u8 key[16], hp[16];
    quic_expand_label(key, 16, secret, "quic key");
    quic_expand_label(d->iv, 12, secret, "quic iv");
    quic_expand_label(hp, 16, secret, "quic hp");
    aes_set_key(&d->aead, key, 16);
    aes_set_key(&d->hp, hp, 16);
    for (int i = 0; i < 32; i++) d->secret[i] = secret[i];
    d->valid = 1;
}
/* key update: new AEAD key and IV from the next secret, the header-protection key stays (RFC 9001 6.1) */
static inline void quic_dir_next(quic_dir_t *dst, const quic_dir_t *cur) {
    u8 ns[32], key[16];
    quic_expand_label(ns, 32, cur->secret, "quic ku");
    quic_expand_label(key, 16, ns, "quic key");
    quic_expand_label(dst->iv, 12, ns, "quic iv");
    aes_set_key(&dst->aead, key, 16);
    dst->hp = cur->hp;
    for (int i = 0; i < 32; i++) dst->secret[i] = ns[i];
    dst->valid = 1;
}
extern const u8 quic_initial_salt_v1[20];
/* Initial secrets come from the client's first destination connection ID (RFC 9001 5.2). tx = client, rx = server. */
static inline void quic_initial_keys(quic_dir_t *tx, quic_dir_t *rx, const u8 *dcid, u32 dcid_len) {
    u8 init[32], cs[32], ss[32];
    hmac_sha256(quic_initial_salt_v1, 20, dcid, dcid_len, init);
    quic_expand_label(cs, 32, init, "client in");
    quic_expand_label(ss, 32, init, "server in");
    quic_dir_set(tx, cs);
    quic_dir_set(rx, ss);
}

/* ------------------------------------------------------------------ connection state */
typedef struct { u8 kind; u8 fin; u8 sidx; u32 off; u32 len; } quic_fr_t;       /* kind 1 = CRYPTO, 2 = STREAM (sidx -> txs[]) */
typedef struct { u8 used, elicit, lvl, nfr; u32 t; u64 pn; quic_fr_t fr[3]; } quic_rec_t;

typedef struct {
    quic_dir_t tx, rx;
    u64 next_pn;
    u64 rx_largest; u8 rx_any;
    u64 alo[QUIC_NACKR], ahi[QUIC_NACKR]; u8 na;            /* received packet numbers, descending ranges */
    u8 ack_needed;
    u8 *ctx; u32 ctx_cap, ctx_len, ctx_sent;                /* CRYPTO bytes we send in this space */
    u8 nrtx; quic_fr_t rtx[6];                              /* frames to send again */
    u8 ping;
    quic_rasm_t crx; u32 crx_done;                          /* CRYPTO bytes we receive, and how many already went to TLS */
} quic_space_t;

typedef struct { u8 used; u32 id; u8 *buf; u32 cap, len, sent; u8 fin, fin_sent; } quic_txs_t;
typedef struct { u8 used; u32 id; quic_rasm_t r; } quic_uni_t;

typedef struct {
    quic_state_t state; quic_fail_t fail; u32 fail_code;
    u32 ip; u16 port;
    u8 scid[QUIC_CID_LEN], odcid[QUIC_CID_LEN];
    u8 dcid[20]; u8 dcid_len;                                /* the server's connection ID we address packets to */
    u8 got_srv_cid; u8 srv_scid[20]; u8 srv_scid_len;
    quic_space_t sp[3];
    quic_rec_t rec[QUIC_NREC];
    u32 t_start, t_last_rx; u8 got_rx;
    u32 pto_ms; u8 pto_count;
    u64 now_packed;
    u8 app_keys, init_dropped, hs_dropped, hs_confirmed;
    u8 kp_tx, kp_rx;                                         /* key phase bits */
    /* the peer's transport parameters */
    u32 peer_max_data, peer_sd_bidi_remote, peer_sd_uni, peer_max_streams_bidi, peer_max_streams_uni; u8 params_ok;
    u32 tx_data_total, rx_total;
    u8 pr_pending; u8 pr[8];
    u8 close_pending, close_app; u32 close_code;
    quic_rasm_t s0; u8 s0_reset;
    quic_uni_t uni[QUIC_UNI_SLOTS];
    quic_txs_t txs[2];                                       /* 0: our control stream (id 2), 1: the request stream (id 0) */
    u8 nack_pkt;                                             /* set while parsing a packet whose data we could not keep: do not acknowledge it */
    u8 dg_pad;                                               /* the datagram being built holds an ack-eliciting Initial: pad it to 1200 */
} quic_t;

extern quic_t qc;

extern u16 quic_listen_port;

static inline u32 quic_elapsed(u32 since) { u32 n = QUIC_RAW_MS(); return n >= since ? n - since : n + (QUIC_RAW_WRAP - since) + 1u; }

static inline void quic_fail(quic_fail_t why, u32 code) {
    if (qc.state == QUIC_FAILED || qc.state == QUIC_CLOSED) return;
    qc.fail = why; qc.fail_code = code; qc.state = QUIC_FAILED;
    qc.close_pending = 1; qc.close_app = 0; qc.close_code = code;       /* best effort: tell the peer, if any key can protect it */
    serial_puts("[QUIC] failed, reason="); serial_put_dec((u32)why); serial_puts(" code=0x"); serial_put_hex32(code); serial_putc('\n');
}

/* ------------------------------------------------------------------ sent-packet records, ACK ranges */
static inline quic_rec_t *quic_rec_alloc(void) {
    for (int i = 0; i < QUIC_NREC; i++) if (!qc.rec[i].used) return &qc.rec[i];
    return 0;
}
static inline int quic_have_free_rec(void) { return quic_rec_alloc() != 0; }

static inline int quic_ack_seen(const quic_space_t *s, u64 pn) {
    for (u32 i = 0; i < s->na; i++) if (pn >= s->alo[i] && pn <= s->ahi[i]) return 1;
    return 0;
}

/* ------------------------------------------------------------------ building packets */
static inline int quic_level_keys(int l) { return qc.sp[l].tx.valid; }
static inline int quic_txs_unsent(const quic_txs_t *t) { return t->used && (t->sent < t->len || (t->fin && !t->fin_sent)); }

static inline int quic_level_has_work(int l) {
    quic_space_t *s = &qc.sp[l];
    if (!s->tx.valid) return 0;
    if (qc.close_pending) return l == (qc.app_keys ? QUIC_LVL_APP : (qc.sp[QUIC_LVL_HS].tx.valid ? QUIC_LVL_HS : QUIC_LVL_INITIAL));
    if (s->ack_needed) return 1;
    if (!quic_have_free_rec()) return 0;
    if (s->ctx_sent < s->ctx_len || s->nrtx || s->ping) return 1;
    if (l == QUIC_LVL_APP && (qc.pr_pending || quic_txs_unsent(&qc.txs[0]) || quic_txs_unsent(&qc.txs[1]))) return 1;
    return 0;
}

static inline void quic_send_dgram(const u8 *d, u32 n) {
    udp_send(net_cfg.my_ip, quic_listen_port, qc.ip, qc.port, d, (u16)n);
}

/* ------------------------------------------------------------------ receiving */
/* RFC 9000 A.3 */
static inline u64 quic_decode_pn(u64 largest, int any, u64 trunc, u32 pnlen) {
    u64 expected = any ? largest + 1 : 0;
    u64 win = 1ull << (8 * pnlen), half = win >> 1, mask = win - 1;
    u64 cand = (expected & ~mask) | trunc;
    if (expected > half && cand <= expected - half && cand < (1ull << 62) - win) return cand + win;
    if (cand > expected + half && cand >= win) return cand - win;
    return cand;
}

static inline int quic_stream_ok_to_receive(u64 id) {
    u32 t = (u32)(id & 3);
    if (t == 0) return id == 0;                       /* client-initiated bidirectional: only our request stream */
    if (t == 3) return 1;                             /* server-initiated unidirectional */
    return 0;                                         /* server-initiated bidirectional (we allow none), client-initiated unidirectional (ours) */
}
static inline quic_uni_t *quic_uni_slot(u32 id) {
    for (int i = 0; i < QUIC_UNI_SLOTS; i++) if (qc.uni[i].used && qc.uni[i].id == id) return &qc.uni[i];
    for (int i = 0; i < QUIC_UNI_SLOTS; i++) if (!qc.uni[i].used) {
        qc.uni[i].used = 1; qc.uni[i].id = id;
        quic_rasm_init(&qc.uni[i].r, QUIC_ARENA + QUIC_OFF_UNI + (u32)i * QUIC_UNI_CAP, QUIC_UNI_CAP);
        return &qc.uni[i];
    }
    return 0;
}

/* Starts a connection to ip:port; `host` is the SNI and the name the certificate must match. Returns immediately; call quic_poll(). */
void quic_connect(u32 ip, u16 port, const char *host, const u8 seed[16]);

/* Writes to one of our send streams (0 = control, 1 = request); fin ends the stream. 0 = does not fit, or the peer's limits forbid it. */
int quic_stream_write(int idx, const u8 *d, u32 n, int fin);

/* Moves the connection forward: timers, retransmission, and anything the receive path queued. */
quic_state_t quic_poll(u64 now_packed);

/* A clean shutdown: tell the server (HTTP/3 code 0x100 = H3_NO_ERROR) and stop. */
void quic_close(u32 app_code);

#endif
