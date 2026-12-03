/* SPDX-License-Identifier: GPL-3.0-only */
/* state.c -- the definitions of apps/web/state.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "apps/web/state.h"
#include "apps/web/fetch.h"
#include "drivers/timer/rtc.h"
#include "gfx/font/font.h"
#include "kernel/types.h"
#include "lib/string/util.h"
#include "net/core/net.h"
#include "net/tls/tls.h"
#include "security/crypto/ecc.h"
#include "ui/textfield.h"
#include "ui/theme.h"
#include "ui/window.h"

/* Which site row (if any) is the source of whatever's currently in
 * http_client -- purely so the content area can show "Loading
 * PYPI.ORG..." instead of a generic "Loading..." that doesn't say what
 * it's loading. -1 means nothing has been requested yet this boot, -2
 * means the URL bar (not a bookmark row) drove the current fetch. */
int web_current_site = -1;

/* Set while PYPI.ORG's DNS lookup is outstanding -- see web_go()/
 * web_poll() below. Kept separate from http_client.state (rather than
 * overloading it) because a DNS failure and an HTTP failure are
 * genuinely different things to report, and http.h shouldn't need to
 * know MiniWeb pokes at its state from outside for a phase that isn't
 * even HTTP yet. */
int web_resolving = 0;

int web_dns_failed = 0;

char web_urlbar_buf[WEB_URLBAR_MAXLEN + 1];

u32  web_urlbar_len = 0;

void web_urlbar_sync(void) { web_urlbar_len = tf_len(web_urlbar_buf); }   /* tf_key() calls this after every change */

int  web_urlbar_focused = 0;

tf_t web_urlbar_tf;                      /* the address bar's caret and selection (ui/textfield.h) */

/* What the URL bar actually asked for, kept around so the status line /
 * "Loading ___..." text can name it instead of just saying "Loading" --
 * same reason web_current_site exists for the two bookmark rows. Also
 * doubles as the Host header string handed to http_get()/https_get(),
 * so it has to outlive the single-line web_urlbar_buf edit field (which
 * the person can keep typing into, or clear, while a fetch from an
 * EARLIER submission is still in flight). */
char web_last_host[WEB_URLBAR_MAXLEN + 1];

char web_last_path[WEB_PATH_MAX];

u16  web_last_port = 0;

int  web_redirects_left = 0;         /* a fetch may follow this many more redirects */

int  web_page_ready = 0;             /* the finished response has been turned into the on-screen page */

int  web_waiting_net = 0;             /* a load was requested before DHCP gave us an IP; it starts when the lease arrives */

int  web_scroll_px = 0;              /* how far the page is scrolled, in pixels */

int  web_doc_h = 0;                  /* the laid-out page's height, in pixels */

char web_title[100];                 /* the page's <title>, for the status line */

int web_close_hit(int px, int py) { return in_rect(px, py, web_btn_close_x(), web_btn_y(), BTN_W, BTN_H); }

int web_min_hit(int px, int py)   { return in_rect(px, py, web_btn_min_x(),   web_btn_y(), BTN_W, BTN_H); }

int web_max_hit(int px, int py)   { return in_rect(px, py, web_btn_max_x(),   web_btn_y(), BTN_W, BTN_H); }

int web_titlebar_drag_hit(int px, int py) {
    if (!in_rect(px, py, web_win.x + 1, web_win.y + 1, web_win.w - 2, TITLEBAR_H)) return 0;
    if (in_rect(px, py, web_btn_min_x(), web_btn_y(), BTN_W, BTN_H)) return 0;
    if (in_rect(px, py, web_btn_max_x(), web_btn_y(), BTN_W, BTN_H)) return 0;
    if (in_rect(px, py, web_btn_close_x(), web_btn_y(), BTN_W, BTN_H)) return 0;
    return 1;
}

int web_tb_pressed = -1;              /* the toolbar button the mouse went down on (it fires on release), -1 = none */

int web_links_open = 0;

int web_links_was_open = 0;     /* the Links drop-down; whether it was open when the click began (a click on the button closes it) */

int web_about_open = 0;

int web_urlbar_hit(int px, int py) {
    return in_rect(px, py, web_urlbar_x(), web_urlbar_y(), web_urlbar_w(), WEB_URLBAR_H);
}

/* Which toolbar button (0..8) or the Links button (9) is under the pointer; -1 = none. */
int web_tb_hit(int px, int py) {
    for (int i = 0; i < WEB_TB_N; i++)
        if (web_tb_shown(i) && in_rect(px, py, web_tb_x(i), web_tb_y(), WEB_TB_BW, WEB_TB_H)) return i;
    if (in_rect(px, py, web_links_x(), web_urlbar_y(), WEB_LINKS_W, WEB_URLBAR_H)) return WEB_TB_LINKS;
    return -1;
}

int web_links_item_at(int px, int py) {
    for (int i = 0; i < WEB_SITE_COUNT; i++)
        if (in_rect(px, py, web_links_pop_x(), web_links_row_y(i), WEB_LINKS_POP_W, WEB_LINKS_ROW_H)) return i;
    return -1;
}

/* MiniWeb's site rows use two different transports on purpose: PYPI.ORG
 * goes over real HTTPS now that src/net/tls/tls.h exists (the site redirects
 * plain HTTP to HTTPS anyway -- fetching it unencrypted just gets back
 * a 301 with nothing to show), while GATEWAY stays deliberately on
 * plain HTTP port 80 against a target that answers with nothing but a
 * fast TCP RST -- that's still a useful, always-reproducible demo of
 * connection-refused handling, and doesn't need (or benefit from)
 * TLS. */
int web_use_https = 0;

/* Builds a 16-byte seed for tls_connect()'s PRNG from the CMOS RTC plus
 * a call counter, so two fetches in the same clock-second still get
 * different seeds. See tls_conn's own rng_state comment for the honest
 * caveat: this is real hardware-clock entropy, but coarse (one-second
 * granularity) and not remotely a hardened CSPRNG -- adequate for this
 * client's actual uses (a public client_random, and an ephemeral
 * X25519 private key on a hobby OS not defending against a
 * sophisticated adversary), not a general-purpose secure RNG. */
static u32 web_entropy_counter = 0;

void web_make_entropy_seed(u8 seed[16]) {
    rtc_time_t t;
    rtc_read(&t);
    web_entropy_counter++;
    seed[0] = (u8)(t.year >> 8);   seed[1] = (u8)t.year;
    seed[2] = (u8)t.month;         seed[3] = (u8)t.day;
    seed[4] = (u8)t.hour;          seed[5] = (u8)t.minute;
    seed[6] = (u8)t.second;        seed[7] = (u8)t.weekday;
    seed[8]  = (u8)(web_entropy_counter >> 24);
    seed[9]  = (u8)(web_entropy_counter >> 16);
    seed[10] = (u8)(web_entropy_counter >> 8);
    seed[11] = (u8)web_entropy_counter;
    /* pad the rest with a simple mix rather than leaving it at zero --
     * costs nothing and avoids handing tls_rng_seed() a suspiciously
     * regular tail */
    for (int i = 12; i < 16; i++) seed[i] = (u8)(seed[i - 12] ^ (0x5A + i));
}

/* Packs the current RTC date/time into the YYYYMMDDHHMMSS format
 * src/net/tls/tls.h's certificate validity checks use. */
u64 web_now_packed(void) {
    rtc_time_t t;
    rtc_read(&t);
    return tls_pack_datetime((u32)t.year, (u32)t.month, (u32)t.day,
                              (u32)t.hour, (u32)t.minute, (u32)t.second);
}

void web_go(int site) {
    web_current_site = site;
    web_redirects_left = 5;
    if (site == WEB_SITE_PYPI) {
        web_start_fetch(1, "pypi.org", 443, "/");
    } else {
        /* the gateway bookmark: dotted-quad of whatever DHCP said the gateway is */
        char gw[20]; u32 gl = 0; gw[0] = 0;
        for (int sh = 24; sh >= 0; sh -= 8) {
            u32 oct = (net_cfg.gateway_ip >> sh) & 0xFF;
            char d[4]; int nd = 0;
            do { d[nd++] = (char)('0' + oct % 10); oct /= 10; } while (oct);
            while (nd) gw[gl++] = d[--nd];
            if (sh) gw[gl++] = '.';
        }
        gw[gl] = 0;
        web_start_fetch(0, gw, 80, "/");
    }
}

/* Is `s` a bare IPv4 address ("10.0.2.2")? A handful of digits and dots
 * is worth checking for on its own, separately from
 * web_looks_like_url() below, because an IP address should skip DNS
 * entirely and go straight to http_get() with that address -- exactly
 * like the GATEWAY bookmark already does -- rather than getting run
 * through dns_resolve() (which only knows how to look up names, not
 * parse an address someone already handed us) or, worse, getting
 * treated as a search query because it doesn't contain a letter. */
int web_parse_ipv4(const char *s, u32 *out_ip) {
    u32 octets[4] = {0, 0, 0, 0};
    int oi = 0, digits_in_octet = 0;
    for (int i = 0; s[i]; i++) {
        char c = s[i];
        if (c >= '0' && c <= '9') {
            octets[oi] = octets[oi] * 10 + (u32)(c - '0');
            digits_in_octet++;
            if (octets[oi] > 255 || digits_in_octet > 3) return 0;
        } else if (c == '.') {
            if (digits_in_octet == 0) return 0; /* ".." or leading dot */
            oi++;
            digits_in_octet = 0;
            if (oi > 3) return 0; /* more than 4 octets */
        } else {
            return 0; /* any letter, colon, slash, space, etc -- not a bare IPv4 literal */
        }
    }
    if (oi != 3 || digits_in_octet == 0) return 0; /* need exactly 4 octets, last one non-empty */
    *out_ip = (octets[0] << 24) | (octets[1] << 16) | (octets[2] << 8) | octets[3];
    return 1;
}

/* Decides whether what the person typed reads as a URL/hostname (goes
 * straight to that site) or as a search query (gets handed to DuckDuckGo
 * Lite instead) -- the same call every real browser's address bar makes,
 * just with a much smaller bag of tricks: no whitespace, and it either
 * contains a '.' (a dot with something on both sides -- "pypi.org",
 * "10.0.2.2") or starts with a scheme this kernel's client could plausibly
 * handle ("http://", "https://"). Anything else -- multiple words, a bare
 * word with no dot ("news"), a trailing-only or leading-only dot -- reads
 * as a search. This deliberately isn't a real URL grammar (no port
 * numbers, no userinfo, no percent-decoding of what's already in the
 * field): MiniWeb only ever calls http_get()/https_get() with a bare
 * host + "/" anyway, so anything this parser can't confidently call a
 * hostname is safer routed to search than guessed at. */
int web_looks_like_url(const char *s) {
    int len = 0, dot_at = -1;
    for (int i = 0; s[i]; i++) {
        char c = s[i];
        if (c == ' ' || c == '\t') return 0; /* any whitespace at all -> definitely a search query */
        if (c == '.' && dot_at < 0 && i > 0 && s[i + 1] != 0) dot_at = i;
        len++;
    }
    if (len == 0) return 0;
    if (len >= 7 && s[0]=='h' && s[1]=='t' && s[2]=='t' && s[3]=='p') return 1; /* http:// or https:// */
    return dot_at >= 0;
}

/* Splits "host/path" (as typed in the URL bar, scheme already stripped)
 * into separate host and path buffers -- host gets truncated at the
 * first '/', path gets everything from that '/' onward, or just "/" if
 * there wasn't one. Doesn't decode percent-escapes or validate
 * anything; this is purely string-splitting, same "trust the network
 * stack to reject what it can't handle" philosophy as the rest of
 * MiniWeb's URL handling. */
/* Percent-encodes `src` into `out` the minimal amount an HTTP request
 * line actually needs: space -> '+' (the traditional query-string
 * convention, and what DuckDuckGo's own search box sends), and any
 * byte outside the safe printable-ASCII set -> %XX. Everything else
 * (letters, digits, and the handful of punctuation marks that are
 * always safe unescaped in a query value) passes through untouched, so
 * an ordinary search phrase stays readable in status text and server
 * logs instead of turning into a wall of %20-style noise. */
/* Returns 1 if the WHOLE of src was encoded, 0 if it did not fit (what is in `out` is then a cut-off query: the
 * caller must not search with it). */
/* Percent-encodes every byte >= 0x80 of a typed address's path (Hangul), in place, when it all fits; a path that does not fit is left alone. */
void web_pct_high(char *path, u32 sz) {
    static const char hex[] = "0123456789ABCDEF";
    u32 n = 0, hi = 0;
    for (; path[n]; n++) if ((unsigned char)path[n] >= 0x80) hi++;
    if (!hi || n + 2 * hi + 1 > sz) return;
    u32 o = n + 2 * hi;
    path[o] = 0;
    for (u32 i = n; i-- > 0; ) {
        unsigned char c = (unsigned char)path[i];
        if (c >= 0x80) { path[--o] = hex[c & 0xF]; path[--o] = hex[c >> 4]; path[--o] = '%'; }
        else path[--o] = (char)c;
    }
}

int web_urlencode(const char *src, char *out, u32 out_sz) {
    static const char hex[] = "0123456789ABCDEF";
    u32 oi = 0, i = 0;
    int complete = 1;
    for (; src[i] && oi + 1 < out_sz; i++) {
        unsigned char c = (unsigned char)src[i];
        int safe = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                   (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~';
        if (c == ' ') {
            out[oi++] = '+';
        } else if (safe) {
            out[oi++] = (char)c;
        } else if (oi + 3 < out_sz) {
            out[oi++] = '%';
            out[oi++] = hex[c >> 4];
            out[oi++] = hex[c & 0xF];
        } else {
            break; /* not enough room left for a full %XX escape -- stop
                     * cleanly rather than emit a truncated one */
        }
    }
    if (src[i]) complete = 0;
    out[oi] = 0;
    return complete;
}

