/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef HTTP_H
#define HTTP_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "net/core/net.h"
#include "net/tcp/tcp.h"
#include "drivers/serial/serial.h"
#include "net/http/httpresp.h"

/* ============================================================
 * http.h -- the payoff for every layer underneath this one: an actual
 * HTTP GET, spoken over this kernel's own TCP, to a real server out on
 * whatever network DHCP found us on. This is "self-sufficient internet
 * connectivity" made literal -- boot, get an address, resolve a
 * hostname (see src/net/udp/dns.h), connect, ask for a page, print what
 * comes back.
 *
 * http_get() itself still takes a raw IP, not a hostname -- turning a
 * name into an address is src/net/udp/dns.h's job, kept as a separate layer
 * on purpose (the same reason ip.h doesn't know about ARP internally:
 * each layer owns exactly one translation, and the caller -- see
 * web_go() in kernel.c -- is the one place that actually needs to know
 * both exist and chain them together).
 *
 * Deliberately NOT here: HTTPS (this kernel has no TLS yet, and writing
 * one badly would be worse than not having one), chunked
 * transfer-encoding support, redirects, cookies, or keep-alive. What's
 * here is exactly enough to GET one small page from one server and see
 * the bytes come back, which is the whole point of the exercise:
 * proving the stack underneath actually works end to end, not building
 * a browser engine.
 *
 * Driven as a poll()-style state machine, same philosophy as TCP itself
 * -- call http_get() once to kick a request off, then call
 * http_poll() once per main-loop iteration until it reports done.
 * Nothing here blocks; a kernel with exactly one thread of execution
 * and a GUI to keep responsive can't afford anything that does.
 * ============================================================ */

#define HTTP_PATH_MAX 1024  /* request path incl. query string: a search URL runs well past the old 128 */

typedef enum {
    HTTP_IDLE = 0,
    HTTP_CONNECTING,
    HTTP_SENDING_REQUEST,
    HTTP_AWAITING_RESPONSE,
    HTTP_DONE,
    HTTP_FAILED,
} http_state_t;

/* The response itself no longer lives in this struct: see httpresp.h (`hr`, HR_BUF) -- a 256KB
 * buffer shared with https.h, plus the header/chunked/redirect parsing that both transports need. */
typedef struct {
    http_state_t state;
    char host_header[80];        /* the Host: header value ("example.com" or "example.com:8080") */
    char path[HTTP_PATH_MAX];
    int  request_sent;
} http_client_t;

extern http_client_t http_client;

void http_get(u32 server_ip, u16 port, const char *host, const char *path);

http_state_t http_poll(void);

#endif
