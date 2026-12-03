/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef H3_H
#define H3_H
#include "kernel/types.h"
#include "security/crypto/ecc.h"
#include "arch/i386/cpu/io.h"
#include "net/quic/quic.h"
#include "net/http/httpresp.h"
#include "drivers/serial/serial.h"

/* ============================================================
 * h3.h -- HTTP/3 (RFC 9114) with QPACK (RFC 9204) on top of quic.h: one GET or POST per connection, the answer handed to httpresp.h as
 * an ordinary HTTP/1.1-shaped response (status line, headers, body), so redirects, Content-Type, the size limits and everything above
 * them behave the same whichever transport carried the page.
 *
 * QPACK without a dynamic table: our SETTINGS announce QPACK_MAX_TABLE_CAPACITY = 0 and QPACK_BLOCKED_STREAMS = 0, so a conforming
 * server can only use the static table and literals (Huffman-coded or not). That removes the encoder and decoder streams entirely --
 * RFC 9204 4.2 lets an endpoint skip creating them in exactly this case -- and a response that nevertheless refers to the dynamic table
 * is refused as H3_QPACK_DECOMPRESSION_FAILED.
 *
 * Alt-Svc: HTTP/3 is discovered the way browsers do it. A page fetched over HTTPS that carries `alt-svc: h3=":443"` makes its host
 * eligible; later loads of that host go over QUIC first. If QUIC fails before any response byte arrives (UDP blocked, no QUIC server,
 * Retry/Version Negotiation which quic.h does not do), the host is marked bad for this session and the load falls back to TLS over TCP.
 * The address bar's `h3://host/path` forces QUIC and shows the failure instead of falling back.
 * ============================================================ */

#define H3_FRAME_DATA      0x00u
#define H3_FRAME_HEADERS   0x01u
#define H3_FRAME_SETTINGS  0x04u
#define H3_HDR_MAX         6144u
#define H3_REQ_MAX         2400u

/* HTTP/3 error codes (RFC 9114 8.1) */
#define H3_NO_ERROR            0x100u
#define H3_GENERAL_PROTOCOL    0x101u
#define H3_INTERNAL_ERROR      0x102u
#define H3_STREAM_CREATION     0x103u
#define H3_CLOSED_CRITICAL     0x104u
#define H3_FRAME_UNEXPECTED    0x105u
#define H3_FRAME_ERROR         0x106u
#define H3_ID_ERROR            0x108u
#define H3_SETTINGS_ERROR      0x109u
#define H3_MISSING_SETTINGS    0x10au
#define H3_MESSAGE_ERROR       0x10eu
#define H3_QPACK_DECOMPRESSION 0x200u

/* ------------------------------------------------------------------ QPACK static table (RFC 9204 Appendix A) */
typedef struct { const char *n, *v; } h3_sf_t;

/* ------------------------------------------------------------------ QPACK integers and strings (RFC 7541 5.1, RFC 9204 4.1) */
static inline u32 h3_put_int(u8 *o, u32 pos, int prefix, u8 flags, u32 v) {
    u32 mx = (1u << prefix) - 1;
    if (v < mx) { o[pos++] = (u8)(flags | v); return pos; }
    o[pos++] = (u8)(flags | mx); v -= mx;
    while (v >= 128) { o[pos++] = (u8)(0x80 | (v & 0x7F)); v >>= 7; }
    o[pos++] = (u8)v;
    return pos;
}

static inline u32 h3_put_str(u8 *o, u32 pos, const char *s) {        /* a raw (non-Huffman) string */
    u32 n = 0; while (s[n]) n++;
    pos = h3_put_int(o, pos, 7, 0x00, n);
    for (u32 i = 0; i < n; i++) o[pos++] = (u8)s[i];
    return pos;
}

/* ------------------------------------------------------------------ the HTTP/3 client */
typedef enum { H3_IDLE = 0, H3_CONNECTING, H3_AWAITING, H3_DONE, H3_FAILED } h3_state_t;
typedef struct { u8 type, got_type, got_settings; u32 pos; } h3_unistate_t;

typedef struct {
    h3_state_t state;
    char host[80], host_header[80], path[1024];
    u32 ip; u16 port; u8 seed[16];
    u8 request_sent;
    int post; const char *post_body; u32 post_len;
    u32 parsed;                  /* bytes of the request stream already consumed */
    u8 in_frame; u32 ftype, flen, frem;
    u8 got_headers, got_final, resp_started, resp_done, forced;
    u32 err;                     /* the HTTP/3 error code that ended the connection (0 = none) */
    h3_unistate_t uni[QUIC_UNI_SLOTS];
    u8 hbuf[H3_HDR_MAX];
    u8 req[H3_REQ_MAX];
} h3_t;
extern h3_t h3;

static inline void h3_fail(u32 code) {
    if (h3.state == H3_FAILED) return;
    serial_puts("[H3] error 0x"); serial_put_hex32(code); serial_putc('\n');
    h3.err = code;
    h3.state = H3_FAILED;
    if (qc.state == QUIC_CONNECTED) quic_close(code);
}

/* ---- Alt-Svc memory (host -> UDP port), for this session ---- */
#define H3_ALT_MAX 16
typedef struct { char host[64]; u16 port; u8 state; } h3_alt_s;
extern h3_alt_s h3_alt[H3_ALT_MAX];
extern u8 h3_force_next;
extern u8 h3_last_used;

static inline int h3_alt_eq(const char *a, const char *b) {
    for (;; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
        if (!x) return 1;
    }
}
static inline int h3_alt_find(const char *host) {
    for (int i = 0; i < H3_ALT_MAX; i++) if (h3_alt[i].state && h3_alt_eq(h3_alt[i].host, host)) return i;
    return -1;
}
void h3_alt_set(const char *host, u16 port, u8 state);
/* Should this host be tried over QUIC, and on which UDP port? */
static inline int h3_wanted(const char *host, u16 tcp_port, u16 *udp_port) {
    if (h3_force_next) { *udp_port = tcp_port; int i = h3_alt_find(host); if (i >= 0 && h3_alt[i].state == 1) *udp_port = h3_alt[i].port; return 1; }
    int i = h3_alt_find(host);
    if (i >= 0 && h3_alt[i].state == 1) { *udp_port = h3_alt[i].port; return 1; }
    return 0;
}

/* ---- the entry points (same shape as tls_connect / tls_poll / tls_close) ---- */
void h3_get(u32 ip, u16 udp_port, const char *host, const char *host_header, const char *path,
                          const u8 seed[16], int forced);

h3_state_t h3_poll(u64 now_packed);

static inline void h3_close(void) { if (qc.state == QUIC_CONNECTED) quic_close(H3_NO_ERROR); }

#endif
