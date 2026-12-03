/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_WEB_STATE_H
#define MW_APPS_WEB_STATE_H
#include "gfx/font/font.h"
#include "kernel/types.h"
#include "security/crypto/ecc.h"
#include "ui/menubar.h"
#include "ui/textfield.h"
#include "ui/theme.h"
#include "ui/window.h"

/* apps/web/state.h -- MINIWEB.MWP state, window geometry, address-bar state, bookmarks.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ============================================================
 * MINIWEB.MWP -- MiniWeb, a tiny HTTP client browser.
 *
 * This is the actual "layer above TCP/HTTP" -- an application a person
 * clicks on, not a headless bring-up probe. Two hardcoded target rows
 * (no DNS resolver exists yet, so there's no address bar to type a
 * hostname into -- see src/net/http/http.h's file header for the same
 * limitation) each fire one HTTP GET through http_get()/http_poll()
 * when clicked, and the response -- or a plain-English reason it
 * failed -- gets drawn as wrapped plain text in the content area below.
 *
 * Reuses the exact same window chrome pattern as SETTING.MWP (own
 * btn_*_x()/hit-test helpers against web_win instead of setting, same
 * ui_titlebar_buttons() calls for the three title bar buttons) rather
 * than trying to generalize that chrome into a shared helper -- two
 * copies of ~15 lines of button-drawing arithmetic is a better trade
 * than a shared abstraction that has to know about both windows'
 * slightly different constant names.
 * ============================================================ */
#define WEB_SITE_ROW_H   16
#define WEB_SITE_COUNT   2
#define WEB_SITE_PYPI    0
#define WEB_SITE_GATEWAY 1

/* Which site row (if any) is the source of whatever's currently in
 * http_client -- purely so the content area can show "Loading
 * PYPI.ORG..." instead of a generic "Loading..." that doesn't say what
 * it's loading. -1 means nothing has been requested yet this boot, -2
 * means the URL bar (not a bookmark row) drove the current fetch. */
extern int web_current_site;
#define WEB_SOURCE_URLBAR -2
/* Set while PYPI.ORG's DNS lookup is outstanding -- see web_go()/
 * web_poll() below. Kept separate from http_client.state (rather than
 * overloading it) because a DNS failure and an HTTP failure are
 * genuinely different things to report, and http.h shouldn't need to
 * know MiniWeb pokes at its state from outside for a phase that isn't
 * even HTTP yet. */
extern int web_resolving;
extern int web_dns_failed;

/* ------------------------------------------------------------
 * URL bar -- a real single-line text field (this kernel's first one;
 * Notepad's edit area is multi-line and SETTING.MWP has no typing at
 * all), sitting above the bookmark rows. Deliberately its own tiny
 * text-editing state rather than reusing notepad_t: a URL bar is a
 * different shape of problem (one line, no newlines, Enter submits
 * instead of inserting, no save/IME-composition ceremony worth
 * borrowing) and bolting it onto notepad_t would mean carrying a whole
 * document buffer + file-slot binding for a field that only ever holds
 * one hostname's worth of text.
 * ------------------------------------------------------------ */
#define WEB_URLBAR_MAXLEN 96
extern char web_urlbar_buf[WEB_URLBAR_MAXLEN + 1];
extern u32  web_urlbar_len;
void web_urlbar_sync(void);
extern int  web_urlbar_focused;
extern tf_t web_urlbar_tf;

/* What the URL bar actually asked for, kept around so the status line /
 * "Loading ___..." text can name it instead of just saying "Loading" --
 * same reason web_current_site exists for the two bookmark rows. Also
 * doubles as the Host header string handed to http_get()/https_get(),
 * so it has to outlive the single-line web_urlbar_buf edit field (which
 * the person can keep typing into, or clear, while a fetch from an
 * EARLIER submission is still in flight). */
extern char web_last_host[WEB_URLBAR_MAXLEN + 1];
#define WEB_PATH_MAX 1024                   /* request path incl. query: redirects to signed or tracking URLs run to several hundred characters, and a cut-off address is a different (broken) address */
extern char web_last_path[WEB_PATH_MAX];
extern u16  web_last_port;
extern int  web_redirects_left;
extern int  web_page_ready;
extern int  web_waiting_net;
extern int  web_scroll_px;
extern int  web_doc_h;
extern char web_title[100];
#define WEB_SB_W 12                         /* scrollbar width, px (= SB_W in ui/scrollbar.h) */
void web_start_fetch(int https, const char *host, u16 port, const char *path);

static inline int web_btn_close_x(void) { return win_btn_close_x(&web_win, 2); }
static inline int web_btn_max_x(void)   { return win_btn_max_x(&web_win, 2); }
static inline int web_btn_min_x(void)   { return win_btn_min_x(&web_win, 2); }
static inline int web_btn_y(void)       { return win_btn_y(&web_win, 1); }

int web_close_hit(int px, int py);
int web_min_hit(int px, int py);
int web_max_hit(int px, int py);

int web_titlebar_drag_hit(int px, int py);

static inline int web_header_y(void) { return web_win.y + TITLEBAR_H + MB_H + 3; }

/* ---- MiniWeb's top, IE3 style: a toolbar of big buttons (32x32 icon + a label under it), the Address row, then the page; the status bar is at the bottom.
 * One set of functions for the geometry so drawing, hit-testing, scrolling and the page layout can never disagree. ---- */
#define WEB_TB_N        9                    /* Back Forward Stop Refresh Home Search Font Mail Edit  (Favorites and Print are left out: there is neither) */
#define WEB_TB_LINKS    9                    /* the "Links" button of the Address row shares the button numbering */
#define WEB_TB_BW       (FONT_CELL * 4 + 6 > 46 ? FONT_CELL * 4 + 6 : 46)   /* a toolbar button's width: a label of the system font fits (50 with the 11-pixel face) */
#define WEB_TB_H        (38 + FONT_CELL)     /* ... and height: 3 + 32 (icon) + 1 + the label + 2 (49 with the 11-pixel face) */
#define WEB_URLBAR_H    18
#define WEB_ADDR_LABEL_W (FONT_CELL * 4 + 18)   /* room for the word "Address" before the field in the system font (62 with the 11-pixel face) */
#define WEB_LINKS_W     46
#define WEB_STATUS_H    17
#define WEB_LOGO_W      52
#define WEB_LINKS_POP_W 150
#define WEB_LINKS_ROW_H 16
extern int web_tb_pressed;
extern int web_links_open;
extern int web_links_was_open;
extern int web_about_open;

static inline int web_tb_y(void) { return web_header_y(); }
static inline int web_tb_x(int i) { return web_win.x + 4 + i * WEB_TB_BW; }
static inline int web_tb_shown(int i) { return web_tb_x(i) + WEB_TB_BW <= web_win.x + web_win.w - 3; }   /* a narrow window drops the buttons that do not fit */
static inline int web_logo_shown(void) { return web_tb_x(WEB_TB_N) + WEB_LOGO_W + 6 <= web_win.x + web_win.w; }
static inline int web_addr_y(void) { return web_tb_y() + WEB_TB_H + 4; }

static inline int web_urlbar_x(void) { return web_win.x + 6 + WEB_ADDR_LABEL_W; }
static inline int web_urlbar_y(void) { return web_addr_y(); }
static inline int web_urlbar_w(void) { return web_win.w - 6 - WEB_ADDR_LABEL_W - 3 - WEB_LINKS_W - 6; }
static inline int web_links_x(void) { return web_urlbar_x() + web_urlbar_w() + 3; }
int web_urlbar_hit(int px, int py);
/* Which toolbar button (0..8) or the Links button (9) is under the pointer; -1 = none. */
int web_tb_hit(int px, int py);
/* The Links drop-down: the two ready-made sites (WEB_SITE_PYPI, WEB_SITE_GATEWAY), right-aligned under the button. */
static inline int web_links_pop_x(void) { return web_links_x() + WEB_LINKS_W - WEB_LINKS_POP_W; }
static inline int web_links_row_y(int i) { return web_urlbar_y() + WEB_URLBAR_H + 1 + i * WEB_LINKS_ROW_H; }
int web_links_item_at(int px, int py);
/* Top of the page body (under the Address row) and the status bar at the bottom of the window. */
static inline int web_content_y(void) { return web_addr_y() + WEB_URLBAR_H + 4; }
static inline int web_status_y(void) { return web_win.y + web_win.h - 3 - WEB_STATUS_H; }

/* MiniWeb's site rows use two different transports on purpose: PYPI.ORG
 * goes over real HTTPS now that src/net/tls/tls.h exists (the site redirects
 * plain HTTP to HTTPS anyway -- fetching it unencrypted just gets back
 * a 301 with nothing to show), while GATEWAY stays deliberately on
 * plain HTTP port 80 against a target that answers with nothing but a
 * fast TCP RST -- that's still a useful, always-reproducible demo of
 * connection-refused handling, and doesn't need (or benefit from)
 * TLS. */
extern int web_use_https;

void web_make_entropy_seed(u8 seed[16]);

/* Packs the current RTC date/time into the YYYYMMDDHHMMSS format
 * src/net/tls/tls.h's certificate validity checks use. */
u64 web_now_packed(void);

void web_go(int site);

/* Is `s` a bare IPv4 address ("10.0.2.2")? A handful of digits and dots
 * is worth checking for on its own, separately from
 * web_looks_like_url() below, because an IP address should skip DNS
 * entirely and go straight to http_get() with that address -- exactly
 * like the GATEWAY bookmark already does -- rather than getting run
 * through dns_resolve() (which only knows how to look up names, not
 * parse an address someone already handed us) or, worse, getting
 * treated as a search query because it doesn't contain a letter. */
int web_parse_ipv4(const char *s, u32 *out_ip);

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
int web_looks_like_url(const char *s);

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
void web_pct_high(char *path, u32 sz);
int web_urlencode(const char *src, char *out, u32 out_sz);

/* Fires off whatever's currently typed in the URL bar: a URL/hostname
 * goes straight to that site over HTTPS (the sensible default for a
 * typed-in address in 2026, and this kernel's TLS stack can already
 * handle it -- see PYPI.ORG's bookmark for proof); anything else gets
 * handed to DuckDuckGo Lite as a search query instead. Either way this
 * is "web_go(), but the destination came from a text field the person
 * typed into instead of a fixed bookmark index" -- same
 * IDLE-state-clearing, same web_resolving/web_dns_failed bookkeeping,
 * just computing the host/path/transport from web_urlbar_buf first. */

#endif
