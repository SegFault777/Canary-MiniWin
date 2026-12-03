/* SPDX-License-Identifier: GPL-3.0-only */
/* http.c -- the definitions of net/http/http.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "net/http/http.h"
#include "drivers/serial/serial.h"
#include "kernel/types.h"
#include "net/core/net.h"
#include "net/http/httpresp.h"
#include "net/tcp/tcp.h"

http_client_t http_client;

void http_get(u32 server_ip, u16 port, const char *host, const char *path) {
    http_client.state = HTTP_CONNECTING;
    hr_reset();
    http_client.request_sent = 0;

    u32 i = 0;
    for (; host[i] && i < sizeof(http_client.host_header) - 8; i++) http_client.host_header[i] = host[i];
    if (port != 80) {                           /* a non-default port belongs in the Host header, per RFC 7230 */
        http_client.host_header[i++] = ':';
        char digits[6]; int nd = 0; u32 pv = port;
        do { digits[nd++] = (char)('0' + pv % 10); pv /= 10; } while (pv && nd < 5);
        while (nd) http_client.host_header[i++] = digits[--nd];
    }
    http_client.host_header[i] = 0;
    for (i = 0; path[i] && i < sizeof(http_client.path) - 1; i++) http_client.path[i] = path[i];
    http_client.path[i] = 0;

    serial_puts("[HTTP] GET ");
    serial_puts(path);
    serial_puts(" from ");
    net_log_ip(server_ip);
    serial_putc('\n');

    tcp_connect(server_ip, port);
}

http_state_t http_poll(void) {
    switch (http_client.state) {
        case HTTP_CONNECTING:
            if (tcp_conn.state == TCP_ESTABLISHED) {
                http_client.state = HTTP_SENDING_REQUEST;
            } else if (tcp_conn.state == TCP_CLOSED) {
                serial_puts("[HTTP] connect failed\n");
                http_client.state = HTTP_FAILED;
            }
            break;

        case HTTP_SENDING_REQUEST:
            if (!http_client.request_sent) {
                char req[2048];
                u32 n = hr_build_request(req, http_client.host_header, http_client.path);
                if (tcp_send_data((const u8 *)req, (u16)n)) http_client.request_sent = 1;
            } else {
                /* Don't wait for the request's ACK: a fast server's response can carry it, and the
                 * old "wait for retx_pending == 0" could stall on a lost ACK. Just start reading. */
                http_client.state = HTTP_AWAITING_RESPONSE;
            }
            break;

        case HTTP_AWAITING_RESPONSE: {
            /* Drain the transport into the shared response buffer -- up to a bounded amount per
             * call so a big page can't stall the UI loop; the rest is picked up next iteration. */
            u8 tmp[4096];
            for (int rounds = 0; rounds < 8 && !hr.complete; rounds++) {
                u16 n = tcp_poll_recv(tmp, sizeof(tmp));
                if (n == 0) break;
                hr_feed(tmp, n);
            }
            if (hr_size_fatal()) {                 /* bigger than the response buffer: fail, don't show a cut-off page */
                serial_puts("[HTTP] response too large for the buffer, failing\n");
                tcp_close();
                http_client.state = HTTP_FAILED;
                break;
            }
            int peer_done = (tcp_conn.peer_fin_seen || tcp_conn.state == TCP_CLOSED) && tcp_conn.recv_len == 0;
            if (hr.complete || peer_done) {
                if (hr.len == 0 && tcp_conn.state == TCP_CLOSED && !tcp_conn.peer_fin_seen) {
                    serial_puts("[HTTP] connection lost before any response\n");
                    http_client.state = HTTP_FAILED;
                    break;
                }
                hr_finish();
                serial_puts("[HTTP] response complete: status=");
                serial_put_dec((u32)hr.status);
                serial_puts(" bytes=");
                serial_put_dec(hr.len);
                serial_putc('\n');
                tcp_close();
                http_client.state = HTTP_DONE;
            }
            break;
        }

        default:
            break;
    }
    return http_client.state;
}

