/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef HTTPRESP_H
#define HTTPRESP_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "arch/i386/mm/memmap.h"

/* ============================================================
 * httpresp.h -- everything about an HTTP RESPONSE that is the same
 * whether the bytes came over plain TCP (http.h) or through TLS
 * (https.h): where they are stored, when the response is complete,
 * how a chunked body is unwrapped, and where a redirect points.
 *
 * WHY THIS EXISTS: http.h and https.h each used to keep a private
 * 4KB response array and simply stopped reading when it filled. The
 * "done" test was "the connection closed AND nothing is left to read",
 * and a full buffer stopped anything being read -- so any page over
 * 4KB never finished at all: the browser sat on "Waiting for response"
 * forever. (DuckDuckGo Lite's results page is tens of KB.) It also
 * knew nothing of Transfer-Encoding: chunked (so a chunked page was
 * shown with hex chunk sizes spliced through it), or of redirects (a
 * 301 from http:// to https:// just displayed the redirect stub).
 *
 * Both clients now feed their bytes here. Storage is a single 256KB
 * buffer in the net arena (memmap.h) -- one request is ever in
 * flight, so one buffer serves both transports.
 * ============================================================ */

#ifndef HR_BUF                       /* (a host-side unit test defines its own array before including this) */
#define HR_BUF ((u8 *)MW_HTTP_BODY_ADDR)
#define HR_BUF_SIZE MW_HTTP_BODY_SIZE
#endif
#define HR_LOCATION_MAX 1200            /* a redirect may point at a path of WEB_PATH_MAX (1024) plus scheme and host */
#define HR_CTYPE_MAX 64

typedef struct {
    u32 len;              /* bytes stored in HR_BUF: headers + (still-chunked) body, as received */
    int truncated;        /* the response was bigger than HR_BUF; the rest was dropped */
    int too_big;          /* the headers promise a body that cannot fit HR_BUF (Content-Length), seen before it all arrives */
    int hdr_done;         /* the blank line ending the headers has arrived */
    u32 body_start;       /* offset in HR_BUF where the body begins */
    int status;           /* 200, 301, 404 ... 0 until the status line has been parsed */
    int chunked;          /* Transfer-Encoding: chunked */
    int have_clen;        /* a Content-Length header was present */
    u32 clen;
    int encoded;          /* Content-Encoding other than identity (gzip/br/deflate): can't decode */
    int complete;         /* we know the response ended (Content-Length reached / last chunk seen) */
    u32 chunk_pos;        /* chunk walker: offset of the next chunk-size line */
    int finished;         /* hr_finish() has run: body_start/body_len describe the final decoded body */
    u32 body_len;         /* length of the decoded body, valid after hr_finish() */
    char location[HR_LOCATION_MAX];   /* Location: header, if any */
    char content_type[HR_CTYPE_MAX];  /* Content-Type: header value, if any */
    u16 alt_h3_port;                  /* Alt-Svc: h3=":PORT" -- the server offers HTTP/3 on this UDP port (0 = no offer) */
} hr_t;

extern hr_t hr;

static inline void hr_reset(void) {
    hr.len = 0; hr.truncated = 0; hr.too_big = 0; hr.hdr_done = 0; hr.body_start = 0; hr.status = 0;
    hr.chunked = 0; hr.have_clen = 0; hr.clen = 0; hr.encoded = 0; hr.complete = 0;
    hr.chunk_pos = 0; hr.finished = 0; hr.body_len = 0;
    hr.location[0] = 0; hr.content_type[0] = 0; hr.alt_h3_port = 0;
}

/* --- tiny string helpers (freestanding: no libc) --- */
static inline char hr_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

/* Does the header line at `p` (up to `end`) start with `name` followed by ':'? (case-insensitive)
 * Returns a pointer to the first byte of the value (whitespace skipped), or 0. */
static inline const u8 *hr_header_value(const u8 *p, const u8 *end, const char *name) {
    while (*name) {
        if (p >= end || hr_lower((char)*p) != *name) return 0;
        p++; name++;
    }
    if (p >= end || *p != ':') return 0;
    p++;
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    return p;
}

static inline void hr_copy_value(char *dst, u32 dst_size, const u8 *v, const u8 *end) {
    u32 n = 0;
    while (v < end && n + 1 < dst_size && *v != '\r' && *v != '\n') dst[n++] = (char)*v++;
    while (n > 0 && (dst[n - 1] == ' ' || dst[n - 1] == '\t')) n--;   /* trailing blanks */
    dst[n] = 0;
}

/* A header value that is a comma-separated LIST of tokens (Transfer-Encoding, Content-Encoding...) must be read
 * token by token, not searched as text: a substring search finds "chunked" inside "notchunked" or
 * "x-chunked-test" and the body then gets parsed as chunks it never contained. Tokens are trimmed of spaces and
 * tabs, compared case-insensitively and cut at ';' (parameters); empty list members are skipped; the value
 * ends at CR/LF/end. Returns a mask:
 *   HR_TOK_HAS   some token equals `word`
 *   HR_TOK_LAST  the LAST token equals `word` (RFC 7230 3.3.1: chunked must be the final transfer coding)
 *   HR_TOK_OTHER some token equals neither `word` nor `word2` (word2 may be NULL) */
#define HR_TOK_HAS   1
#define HR_TOK_LAST  2
#define HR_TOK_OTHER 4
static inline int hr_tok_eq(const u8 *ts, const u8 *te, const char *word) {
    u32 wl = 0; while (word[wl]) wl++;
    if ((u32)(te - ts) != wl) return 0;
    for (u32 k = 0; k < wl; k++) if (hr_lower((char)ts[k]) != word[k]) return 0;
    return 1;
}

static inline int hr_hexval(u8 c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Appends received bytes. Returns how many were actually stored (less than `n` only when the
 * buffer is full -- the caller should keep DRAINING its transport anyway, or the connection
 * never finishes; see the `truncated` note above). Never fails, never overruns. */
u32 hr_feed(const u8 *data, u32 n);

/* Called once, when the response has ended (transport closed, or hr.complete). Unwraps a chunked
 * body IN PLACE (the write cursor can never overtake the read cursor, so a forward copy is safe)
 * and fixes body_start/body_len. After this, HR_BUF + hr.body_start is the page. */
void hr_finish(void);

static inline int hr_is_redirect(void) {
    return (hr.status == 301 || hr.status == 302 || hr.status == 303 || hr.status == 307 || hr.status == 308)
           && hr.location[0] != 0;
}

/* True when this response is too big to hold and the part that did not fit matters. Showing the first 256KB of
 * a bigger page as if it were the page changes its meaning (and used to be reported as success); the clients
 * turn this into an explicit failure. A redirect is exempt: its body is never shown, only Location is used. */
static inline int hr_size_fatal(void) {
    return (hr.truncated || hr.too_big) && !hr_is_redirect();
}

/* A form submitted with method="post": the next request built is a POST carrying this urlencoded body. The
 * browser UI sets it right after starting the fetch and web_start_fetch() clears it, so a redirect (303 -> GET)
 * or any later navigation goes back to plain GETs by itself. */
#define HR_POST_MAX 400
extern char hr_post_body[HR_POST_MAX + 1];
extern u32  hr_post_len;
extern int  hr_post_active;

static inline void hr_set_post(const char *body) {
    u32 n = 0;
    while (body[n] && n < HR_POST_MAX) { hr_post_body[n] = body[n]; n++; }
    hr_post_body[n] = 0; hr_post_len = n; hr_post_active = 1;
}

/* Builds the request text into `out` (which must hold at least 2048 bytes); returns its length.
 * Headers a real server expects from a browser -- and some (DuckDuckGo among them) reject a request
 * without a plausible User-Agent. "Accept-Encoding: identity" because we cannot decompress. */
u32 hr_build_request(char *out, const char *host_header, const char *path);

#endif
