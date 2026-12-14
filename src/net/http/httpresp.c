/* SPDX-License-Identifier: GPL-3.0-only */
/* httpresp.c -- the definitions of net/http/httpresp.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "net/http/httpresp.h"
#include "arch/i386/mm/memmap.h"
#include "kernel/types.h"

hr_t hr;

static inline int hr_value_tokens(const u8 *v, const u8 *end, const char *word, const char *word2) {
    int flags = 0, last_is = 0;
    const u8 *p = v;
    for (;;) {
        while (p < end && (*p == ' ' || *p == '\t' || *p == ',')) p++;
        if (p >= end || *p == '\r' || *p == '\n') break;
        const u8 *ts = p;
        while (p < end && *p != ',' && *p != ';' && *p != '\r' && *p != '\n') p++;
        const u8 *te = p;
        while (te > ts && (te[-1] == ' ' || te[-1] == '\t')) te--;
        while (p < end && *p != ',' && *p != '\r' && *p != '\n') p++;     /* skip ;parameters */
        if (te == ts) continue;
        if (hr_tok_eq(ts, te, word)) { flags |= HR_TOK_HAS; last_is = 1; }
        else { last_is = 0; if (!(word2 && hr_tok_eq(ts, te, word2))) flags |= HR_TOK_OTHER; }
    }
    if (last_is) flags |= HR_TOK_LAST;
    return flags;
}

/* Parses the status line and headers once the blank line has been seen. */
static inline void hr_parse_headers(u32 header_end /* offset of the first byte AFTER \r\n\r\n */) {
    const u8 *p = HR_BUF, *end = HR_BUF + header_end;
    /* status line: "HTTP/1.1 200 OK" */
    while (p < end && *p != ' ' && *p != '\n') p++;
    while (p < end && *p == ' ') p++;
    int code = 0;
    while (p < end && *p >= '0' && *p <= '9') { code = code * 10 + (*p - '0'); p++; }
    hr.status = code;
    while (p < end && *p != '\n') p++;
    if (p < end) p++;

    while (p < end) {
        const u8 *line_end = p;
        while (line_end < end && *line_end != '\n') line_end++;
        const u8 *v;
        if ((v = hr_header_value(p, line_end, "content-length"))) {
            u32 n = 0;
            while (v < line_end && *v >= '0' && *v <= '9') { n = n * 10 + (u32)(*v - '0'); v++; }
            hr.have_clen = 1; hr.clen = n;
        } else if ((v = hr_header_value(p, line_end, "transfer-encoding"))) {
            /* chunked only counts when it is the FINAL coding; any coding we cannot undo (gzip, a typo, an
             * unknown token) means the body is not something we can show as text. */
            int fl = hr_value_tokens(v, line_end, "chunked", "identity");
            if ((fl & HR_TOK_HAS) && (fl & HR_TOK_LAST)) hr.chunked = 1;
            if (fl & HR_TOK_OTHER) hr.encoded = 1;
            if ((fl & HR_TOK_HAS) && !(fl & HR_TOK_LAST)) hr.encoded = 1;      /* chunked applied and then something else on top */
        } else if ((v = hr_header_value(p, line_end, "content-encoding"))) {
            if (hr_value_tokens(v, line_end, "identity", 0) & HR_TOK_OTHER) hr.encoded = 1;
        } else if ((v = hr_header_value(p, line_end, "location"))) {
            hr_copy_value(hr.location, sizeof(hr.location), v, line_end);
        } else if ((v = hr_header_value(p, line_end, "content-type"))) {
            hr_copy_value(hr.content_type, sizeof(hr.content_type), v, line_end);
        } else if ((v = hr_header_value(p, line_end, "alt-svc"))) {
            /* h3=":443"; ma=86400 -- an offer for the SAME host only (an explicit host before the colon is ignored). `clear` withdraws it. */
            for (const u8 *q = v; q + 5 < line_end; q++) {
                if (q[0] == 'h' && q[1] == '3' && q[2] == '=' && q[3] == '"' && q[4] == ':') {
                    u32 port = 0; const u8 *d = q + 5;
                    while (d < line_end && *d >= '0' && *d <= '9' && port < 65535) { port = port * 10 + (u32)(*d - '0'); d++; }
                    if (d < line_end && *d == '"' && port > 0 && port < 65536) hr.alt_h3_port = (u16)port;
                    break;
                }
            }
        }
        p = line_end < end ? line_end + 1 : end;
    }
}

/* Reads the hex chunk-size on the line [p, line_end) (a ';' starts an extension, which is ignored). Returns 0 when the line does not start with a hex digit (garbage),
 * -1 when the size has more than 8 hex digits (it would not fit a u32: a size is never "truncated" into some other number), else 1 with *size set.
 * (Issue #1: sizes near 0xFFFFFFFF made `next` wrap around to the same offset, which froze the whole system, and let hr_finish() write past HR_BUF.) */
static inline int hr_chunk_size(u32 p, u32 line_end, u32 *size) {
    u32 sz = 0; int digits = 0;
    for (u32 i = p; i < line_end; i++) {
        int h = hr_hexval(HR_BUF[i]);
        if (h < 0) break;
        if (++digits > 8) return -1;
        sz = (sz << 4) | (u32)h;
    }
    *size = sz;
    return digits ? 1 : 0;
}

/* Advances the chunk walker as far as the bytes received so far allow. Sets hr.complete when the
 * terminating zero-size chunk has fully arrived (its size line is enough -- trailers, if any,
 * follow it but we've closed the connection by then, so we don't wait for them). */
static inline void hr_walk_chunks(void) {
    for (;;) {
        u32 p = hr.chunk_pos;
        u32 line_end = p;
        while (line_end + 1 < hr.len && !(HR_BUF[line_end] == '\r' && HR_BUF[line_end + 1] == '\n')) line_end++;
        if (line_end + 1 >= hr.len) return;                      /* size line not fully here yet */
        u32 size;
        int ok = hr_chunk_size(p, line_end, &size);
        if (ok <= 0) { hr.complete = 1; return; }                /* garbage (or a size that cannot be real): stop waiting, decode what we have */
        if (size == 0) { hr.complete = 1; return; }
        /* size line + data + trailing CRLF, checked by SUBTRACTION so nothing can wrap: line_end + 1 < hr.len holds here */
        if (line_end + 4 > hr.len || size > hr.len - (line_end + 4)) return;     /* this chunk's data not fully here yet */
        hr.chunk_pos = line_end + 4 + size;                      /* always past p, never past hr.len */
    }
}

/* Appends received bytes. Returns how many were actually stored (less than `n` only when the
 * buffer is full -- the caller should keep DRAINING its transport anyway, or the connection
 * never finishes; see the `truncated` note above). Never fails, never overruns. */
u32 hr_feed(const u8 *data, u32 n) {
    u32 room = HR_BUF_SIZE - hr.len;
    u32 take = n < room ? n : room;
    if (take < n) hr.truncated = 1;
    for (u32 i = 0; i < take; i++) HR_BUF[hr.len + i] = data[i];
    u32 old = hr.len;
    hr.len += take;

    if (!hr.hdr_done) {
        u32 from = old >= 3 ? old - 3 : 0;
        for (u32 i = from; i + 3 < hr.len; i++) {
            if (HR_BUF[i] == '\r' && HR_BUF[i+1] == '\n' && HR_BUF[i+2] == '\r' && HR_BUF[i+3] == '\n') {
                hr.hdr_done = 1;
                hr.body_start = i + 4;
                hr_parse_headers(hr.body_start);
                hr.chunk_pos = hr.body_start;
                /* A Content-Length that cannot fit the buffer is known NOW; don't download megabytes to
                 * find out (compared as "clen > room" so a huge value can't wrap the addition). */
                if (hr.have_clen && !hr.chunked && hr.clen > HR_BUF_SIZE - hr.body_start) hr.too_big = 1;
                break;
            }
        }
    }
    if (hr.hdr_done && !hr.complete) {
        if (hr.chunked) hr_walk_chunks();
        else if (hr.have_clen && hr.len - hr.body_start >= hr.clen) hr.complete = 1;
        /* a HEAD-less 1xx/204/304 has no body at all */
        if (hr.status == 204 || hr.status == 304 || (hr.status >= 100 && hr.status < 200)) hr.complete = 1;
    }
    return take;
}

/* Called once, when the response has ended (transport closed, or hr.complete). Unwraps a chunked
 * body IN PLACE (the write cursor can never overtake the read cursor, so a forward copy is safe)
 * and fixes body_start/body_len. After this, HR_BUF + hr.body_start is the page. */
void hr_finish(void) {
    if (hr.finished) return;
    if (!hr.hdr_done) {                       /* no complete header block: show whatever arrived as-is */
        hr.body_start = 0; hr.body_len = hr.len; hr.finished = 1; return;
    }
    if (hr.chunked) {
        u32 r = hr.body_start, w = hr.body_start;
        while (r < hr.len) {
            u32 line_end = r;
            while (line_end + 1 < hr.len && !(HR_BUF[line_end] == '\r' && HR_BUF[line_end + 1] == '\n')) line_end++;
            if (line_end + 1 >= hr.len) break;
            u32 size;
            if (hr_chunk_size(r, line_end, &size) <= 0 || size == 0) break;
            u32 data = line_end + 2;
            u32 avail = hr.len - data;                 /* line_end + 1 < hr.len, so this does not wrap */
            u32 take = size < avail ? size : avail;    /* a truncated final chunk still yields its bytes */
            for (u32 i = 0; i < take; i++) HR_BUF[w + i] = HR_BUF[data + i];
            w += take;
            if (size > avail) break;                   /* ... and it is the last thing there is: stop, the cursor must not go on past the end */
            r = data + size + 2;                       /* size <= avail, so no wrap */
        }
        hr.body_len = w - hr.body_start;
    } else {
        hr.body_len = hr.len - hr.body_start;
        if (hr.have_clen && hr.clen < hr.body_len) hr.body_len = hr.clen;   /* ignore any garbage after the declared length */
    }
    hr.finished = 1;
}

char hr_post_body[HR_POST_MAX + 1];

u32  hr_post_len;

int  hr_post_active;

/* Builds the request text into `out` (which must hold at least 2048 bytes); returns its length.
 * Headers a real server expects from a browser -- and some (DuckDuckGo among them) reject a request
 * without a plausible User-Agent. "Accept-Encoding: identity" because we cannot decompress. */
u32 hr_build_request(char *out, const char *host_header, const char *path) {
    u32 pos = 0;
    char clen[12]; u32 cl = 0;
    if (hr_post_active) { char d[12]; int nd = 0; u32 v = hr_post_len; do { d[nd++] = (char)('0' + v % 10); v /= 10; } while (v && nd < 10); while (nd) clen[cl++] = d[--nd]; }
    clen[cl] = 0;
    const char *parts[] = {
        hr_post_active ? "POST " : "GET ", path, " HTTP/1.1\r\nHost: ", host_header,
        "\r\nUser-Agent: Mozilla/5.0 (compatible; MiniWin/1.0; +https://github.com/SegFault777/MiniWin)"
        "\r\nAccept: text/html,text/plain;q=0.9,*/*;q=0.5"
        "\r\nAccept-Language: en-US,en;q=0.9,ko;q=0.8"
        "\r\nAccept-Encoding: identity",
        hr_post_active ? "\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: " : "",
        hr_post_active ? clen : "",
        "\r\nConnection: close\r\n\r\n",
        hr_post_active ? hr_post_body : ""
    };
    for (unsigned k = 0; k < sizeof(parts) / sizeof(parts[0]); k++) {
        for (u32 i = 0; parts[k][i] && pos < 1900; i++) out[pos++] = parts[k][i];
    }
    out[pos] = 0;
    return pos;
}

