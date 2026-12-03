/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef HTTPS_H
#define HTTPS_H
#include "kernel/types.h"
#include "security/crypto/ecc.h"
#include "arch/i386/cpu/io.h"
#include "net/core/net.h"
#include "net/tls/tls.h"
#include "drivers/serial/serial.h"
#include "net/http/httpresp.h"
#include "net/quic/h3.h"

/* ============================================================
 * https.h -- http.h's counterpart, speaking exactly the same HTTP/1.1
 * GET dialect but through src/net/tls/tls.h instead of talking to
 * src/net/tcp/tcp.h directly. Structurally this is http.h with every
 * tcp_* call swapped for its tls_* equivalent (tls_connect() instead of
 * tcp_connect(), tls_send_app_data() instead of tcp_send_data(), and so
 * on) -- the HTTP-level logic (build a GET request, wait for the
 * response, notice when it's done) doesn't change at all between plain
 * and encrypted transport, which is exactly the point of having built
 * tls.h with an interface that mirrors tcp.h's own.
 *
 * Same scope limits as http.h: no redirects, no chunked
 * transfer-encoding, no keep-alive, no cookies. Plus tls.h's own limits
 * on top: one cipher suite, no session resumption, no TLS 1.3. A page
 * this can't fetch is a reason to note the limitation, not a reason to
 * silently pretend it isn't there.
 * ============================================================ */

#define HTTPS_PATH_MAX 1024

typedef enum {
    HTTPS_IDLE = 0,
    HTTPS_CONNECTING,       /* TLS handshake in progress */
    HTTPS_SENDING_REQUEST,
    HTTPS_AWAITING_RESPONSE,
    HTTPS_DONE,
    HTTPS_FAILED,
} https_state_t;

/* Like http.h, the response lives in httpresp.h's shared buffer, not in here. */
typedef struct {
    https_state_t state;
    char host_header[80];
    char path[HTTPS_PATH_MAX];
    int  request_sent;
    int  use_h3;              /* this load runs over QUIC (h3.h) instead of TLS over TCP */
    char bare_host[80];       /* the name without :port: SNI, certificate check, Alt-Svc key */
    u32  ip; u16 port; u8 seed[16];
} https_client_t;

extern https_client_t https_client;

void https_get(u32 server_ip, u16 port, const char *host, const char *path, const u8 entropy_seed[16]);

https_state_t https_poll(u64 now_packed);

#endif
