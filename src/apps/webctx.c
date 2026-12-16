/* SPDX-License-Identifier: GPL-3.0-only */
/* NOT in src/apps/web/: the static variables of that directory are the state this file swaps (linker/i386/link.ld, .webstate), and the swapper's own must not be among them. */
#include "apps/web/ctx.h"
#include "apps/web/fetch.h"
#include "apps/web/state.h"
#include "apps/web/view.h"
#include "apps/notepad/windows.h"
#include "arch/i386/mm/memmap.h"
#include "drivers/console/vga.h"
#include "mm/heap/mm.h"
#include "net/http/http.h"
#include "net/http/httpresp.h"
#include "net/http/https.h"
#include "net/tls/tls.h"
#include "net/udp/dns.h"
#include "ui/window.h"
#include "ui/theme.h"
#include "ui/widgets.h"
#include "ui/icon16.h"

extern u8 _webst_start[], _webst_end[];                       /* linker/i386/link.ld: the static state of the web engine and of MiniWeb */

#define RD_BYTES  ((u32)(MW_RD_END - MW_RD_BASE))
#define ST_BYTES  ((u32)(_webst_end - _webst_start))
#define PAGES(b)  (((b) + 4095u) >> 12)

static int engine_used;                                         /* a MiniWeb window has been opened at least once since boot */
static u8 *tmpl;                                                /* the initial .webstate: the state a new window starts from */
static u8 *snap[WEB_MAX];                                       /* the state of a window that is open but not the owner: RD_BYTES of the engine region, then ST_BYTES */
static u32 *pic[WEB_MAX];                                       /* what that window looked like (visible part of the screen at that time) */
static int pic_x[WEB_MAX], pic_y[WEB_MAX], pic_w[WEB_MAX], pic_h[WEB_MAX];     /* where, in window coordinates, the picture's top-left was, and its size */

void web_ctx_init(void) {
    if (tmpl) return;
    tmpl = (u8 *)mm_pages_alloc(PAGES(ST_BYTES));
    if (tmpl) mm_copy(tmpl, _webst_start, ST_BYTES);
}

static u8 *snap_new(void) { return (u8 *)mm_pages_alloc(PAGES(RD_BYTES + ST_BYTES)); }
static void snap_free(int i) { if (snap[i]) { mm_pages_free(snap[i], PAGES(RD_BYTES + ST_BYTES)); snap[i] = 0; } }
static void pic_free(int i)  { if (pic[i]) { mm_pages_free(pic[i], PAGES((u32)pic_w[i] * (u32)pic_h[i] * 4u)); pic[i] = 0; } }

static void state_out(int i) { mm_copy(snap[i], (void *)MW_RD_BASE, RD_BYTES); mm_copy(snap[i] + RD_BYTES, _webst_start, ST_BYTES); }
static void state_in(int i)  { mm_copy((void *)MW_RD_BASE, snap[i], RD_BYTES); mm_copy(_webst_start, snap[i] + RD_BYTES, ST_BYTES); }
/* The HTTP / HTTPS clients and the received response are the network's, not a window's: whatever they hold (a finished response, a half-read one) was for the window that is going
 * away, and must not be taken for the answer to a request of the window that comes. (Found by the first test: a new window showed the page of the old one.) */
static void net_quiet(void) { http_client.state = HTTP_IDLE; https_client.state = HTTPS_IDLE; hr_reset(); dns_client.fail[0] = 0; }

/* ... but the page that says WHY a load failed ("Could not connect", "No such host ...", the TLS error) is drawn from that network state, so a window keeps the small part of it
 * that the page needs, and gets it back when it becomes the owner again. */
typedef struct { u8 http_failed, https_failed; int tls_reason; u32 alert; int truncated, too_big; char dns_fail[sizeof dns_client.fail]; } netv_t;
static netv_t netv[WEB_MAX];
static void net_save(int i) {
    netv_t *n = &netv[i];
    n->http_failed = http_client.state == HTTP_FAILED; n->https_failed = https_client.state == HTTPS_FAILED;
    n->tls_reason = (int)tls_conn.fail_reason; n->alert = (u32)tls_conn.alert_desc; n->truncated = hr.truncated; n->too_big = hr.too_big;
    for (u32 k = 0; k < sizeof n->dns_fail; k++) n->dns_fail[k] = dns_client.fail[k];
}
static void net_restore(int i) {
    netv_t *n = &netv[i];
    net_quiet();
    if (n->http_failed) http_client.state = HTTP_FAILED;
    if (n->https_failed) https_client.state = HTTPS_FAILED;
    tls_conn.fail_reason = n->tls_reason; tls_conn.alert_desc = (u8)n->alert; hr.truncated = n->truncated; hr.too_big = n->too_big;
    for (u32 k = 0; k < sizeof n->dns_fail; k++) dns_client.fail[k] = n->dns_fail[k];
}
static void state_fresh(void) { if (tmpl) mm_copy(_webst_start, tmpl, ST_BYTES); mm_zero((void *)MW_RD_BASE, RD_BYTES); }      /* the live place holds a new window's state */

/* Takes the picture of the owner's window: it is drawn once more (into the back buffer, which the next frame draws over anyway) and the visible part is copied. */
static void pic_take(int i) {
    window_t *w = &web_wins[i];
    if (w->minimized) { pic_free(i); return; }
    int x0 = w->x < 0 ? 0 : w->x, y0 = w->y < 0 ? 0 : w->y;
    int x1 = w->x + w->w > vga_w ? vga_w : w->x + w->w, y1 = w->y + w->h > vga_h ? vga_h : w->y + w->h;
    if (x1 <= x0 || y1 <= y0) { pic_free(i); return; }
    pic_free(i);
    pic_w[i] = x1 - x0; pic_h[i] = y1 - y0; pic_x[i] = x0 - w->x; pic_y[i] = y0 - w->y;
    pic[i] = (u32 *)mm_pages_alloc(PAGES((u32)pic_w[i] * (u32)pic_h[i] * 4u));
    if (!pic[i]) return;
    int keep = web_idx;
    web_idx = i; draw_web_window(); web_idx = keep;                  /* i IS the owner here; the assignment only says it plainly */
    for (int y = 0; y < pic_h[i]; y++) mm_copy(pic[i] + (u32)y * (u32)pic_w[i], &backbuf[(y0 + y) * vga_w + x0], (u32)pic_w[i] * 4u);
}

void web_activate(int id) {
    if (!WEB_IS(id)) return;
    int to = id - WIN_ID_WEB;
    if (to == web_idx || !web_wins[to].open || !snap[to]) return;
    int from = web_idx;
    if (web_wins[from].open) {
        if (web_busy()) web_stop();                                 /* a load belongs to the owner and does not outlive its ownership */
        pic_take(from);
        if (!snap[from]) snap[from] = snap_new();
        if (!snap[from]) return;                                    /* no memory to put it away: stay as we are */
        state_out(from);
        net_save(from);
    }
    state_in(to);
    net_restore(to);
    snap_free(to);                                                  /* the live place holds it now */
    web_idx = to;
    pic_free(to);
}

int web_open_window(void) {
    int i;
    for (i = 0; i < WEB_MAX; i++) if (!web_wins[i].open) break;
    if (i == WEB_MAX) { if (web_win.minimized) win_restore(web_id()); win_z_raise(web_id()); return 0; }
    int others = 0;
    for (int k = 0; k < WEB_MAX; k++) if (web_wins[k].open) others = 1;
    web_wins[i] = (window_t)WEB_WIN0(i);
    web_wins[i].open = 1;
    if (!others) {                                                  /* the first one: the live place is free */
        web_idx = i;
        for (u32 k = 0; k < sizeof netv[i]; k++) ((u8 *)&netv[i])[k] = 0;
        if (engine_used) { state_fresh(); net_quiet(); }            /* a window was open before: what it left is cleared; the FIRST open ever takes the engine as boot left it
                                                                     * (the autotest URL, a load already running, ... are the state of this window) */
        engine_used = 1;
    } else {                                                        /* another one owns the engine: this one's new state is put away first, then it takes over */
        for (u32 k = 0; k < sizeof netv[i]; k++) ((u8 *)&netv[i])[k] = 0;
        snap[i] = snap_new();
        if (!snap[i]) { web_wins[i].open = 0; return 0; }
        if (tmpl) mm_copy(snap[i] + RD_BYTES, tmpl, ST_BYTES);
        mm_zero(snap[i], RD_BYTES);
        web_activate(WIN_ID_WEB + i);
        if (web_idx != i) { snap_free(i); web_wins[i].open = 0; return 0; }
    }
    web_opened();
    win_z_raise(WIN_ID_WEB + i);
    return 1;
}

void web_close_window(int id) {
    if (!WEB_IS(id)) return;
    int i = id - WIN_ID_WEB;
    if (!web_wins[i].open) return;
    if (i == web_idx && web_busy()) web_stop();
    web_wins[i].open = 0; web_wins[i].minimized = 0;
    win_z_remove(id);
    pic_free(i);
    if (i != web_idx) { snap_free(i); return; }
    for (int k = 0; k < WEB_MAX; k++)                               /* the owner went: hand the engine to another open window, or leave the live place clean */
        if (web_wins[k].open && snap[k]) { state_in(k); net_restore(k); snap_free(k); pic_free(k); web_idx = k; return; }
    state_fresh();
    net_quiet();
}

void web_draw_inactive(int id) {
    int i = id - WIN_ID_WEB;
    window_t *w = &web_wins[i];
    ui_window_frame_ic(w->x, w->y, w->w, w->h, w->maximized, "MINIWEB.MWP", IC_WEB);
    if (!pic[i]) return;
    for (int y = 0; y < pic_h[i]; y++)
        for (int x = 0; x < pic_w[i]; x++) bb_putpixel(w->x + pic_x[i] + x, w->y + pic_y[i] + y, pic[i][y * pic_w[i] + x]);
}
