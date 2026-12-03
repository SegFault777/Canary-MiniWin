/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef RENDER_H
#define RENDER_H
#include "gfx/font/font.h"
#include "gfx/img.h"
#include "kernel/types.h"
#include "web/css.h"
#include "web/dom.h"
#include "web/layout.h"
#include "font_latin_data.h"
#include "font_ko_data.h"

/* ============================================================
 * render.h -- the glue and the paint box of MiniWeb's HTML5 engine.
 *
 *   LOADING    rd_load_html / rd_load_plain / rd_load_message turn bytes into
 *              a DOM; rd_relayout() lays it out for the current window width.
 *   PAINTING   rd_paint() walks the display list and draws what intersects
 *              the viewport: rectangles, glyph runs (the 11x11 bitmap fonts,
 *              scaled with nearest-neighbour for big headings, smeared for
 *              bold, sheared for italic), bullets, image placeholders and form
 *              controls. Clipping is per-pixel against the viewport so a
 *              half-scrolled line is cut exactly where the window ends.
 *   HIT TEST   rd_hit() says what is under a document coordinate: a link,
 *              a form control, or a <summary>.
 *   FORMS      the few pieces of state a static page needs to be usable: which
 *              text field has the keyboard, what was typed, which boxes are
 *              ticked, which <option> is showing -- plus rd_form_query() which
 *              turns a form into the application/x-www-form-urlencoded string
 *              a GET (or POST) wants.
 *
 * The graphics backend is injected by macro so this file runs on the host too
 * (tools/test/host_render.c draws into a PNG-bound array):
 *     RD_PUTPIXEL(x, y, color)   color is whatever RD_COLOR() returned
 *     RD_FILLRECT(x, y, w, h, color)
 *     RD_COLOR(0xRRGGBB)
 * ============================================================ */

#ifndef RD_PUTPIXEL
#include "drivers/console/vga.h"
#define RD_PUTPIXEL(x, y, c) bb_putpixel((x), (y), (c))
#define RD_FILLRECT(x, y, w, h, c) bb_fillrect((x), (y), (w), (h), (c))
#define RD_COLOR(rgb) RGB((u8)(((rgb) >> 16) & 255), (u8)(((rgb) >> 8) & 255), (u8)((rgb) & 255))
#endif

/* ---------- clipping ---------- */
extern int rc_x0;
extern int rc_y0;
extern int rc_x1;
extern int rc_y1;

static inline void rp_px(int x, int y, u32 c) {
    if (x >= rc_x0 && x < rc_x1 && y >= rc_y0 && y < rc_y1) RD_PUTPIXEL(x, y, c);
}
static inline void rp_fill(int x, int y, int w, int h, u32 c) {
    int x1 = x + w, y1 = y + h;
    if (x < rc_x0) x = rc_x0;
    if (y < rc_y0) y = rc_y0;
    if (x1 > rc_x1) x1 = rc_x1;
    if (y1 > rc_y1) y1 = rc_y1;
    if (x1 > x && y1 > y) RD_FILLRECT(x, y, x1 - x, y1 - y, c);
}

/* ============================================================
 * rounded boxes, gradients, rings
 * ============================================================ */
static inline u32 rp_c(u32 rgb);
static inline int rp_isqrt(int v) { int r = 0; while ((r + 1) * (r + 1) <= v) r++; return r; }
/* how far in from the box's left/right edge a corner of radius r cuts row j (0 = the row on the very edge) */
static inline int rp_inset(int r, int j) {
    if (j >= r || r <= 0) return 0;
    int dy = 2 * (r - j) - 1;
    int dx2 = 4 * r * r - dy * dy;
    return r - (rp_isqrt(dx2) + 1) / 2;
}
static inline u32 rp_lerp(u32 a, u32 b, int num, int den) {
    if (den <= 0) return a;
    int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255, br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
    return (u32)((ar + (br - ar) * num / den) << 16 | (ag + (bg - ag) * num / den) << 8 | (ab + (bb - ab) * num / den));
}
static inline int rp_rad(int r, int w, int h) { int m = (w < h ? w : h) / 2; return r > m ? m : r; }

/* ============================================================
 * glyphs
 * ============================================================ */
static inline const u16 *rp_ko_glyph(int cp) {
    if (cp >= KO_SYLLABLE_BASE && cp < KO_SYLLABLE_BASE + KO_SYLLABLE_COUNT) return font8x8_ko[cp - KO_SYLLABLE_BASE];
    if (cp >= KO_JAMO_BASE && cp < KO_JAMO_BASE + KO_JAMO_COUNT) return font8x8_ko_jamo[cp - KO_JAMO_BASE];
    return 0;
}

static inline const u16 *rp_latin(u8 c) {
    if (c < FONT_LATIN_FIRST_CP || c >= FONT_LATIN_FIRST_CP + FONT_LATIN_COUNT) c = '?';
    return font_latin[c - FONT_LATIN_FIRST_CP];
}

/* ============================================================
 * form control state
 * ============================================================ */
#define RD_CTL_MAX 16
#define RD_CTL_TEXT 160
typedef struct { u32 node; int len; int sel; u8 checked, flags; char text[RD_CTL_TEXT]; } rd_ctl_t;   /* flags: 1 = text edited, 2 = checked state set */
extern rd_ctl_t rd_ctls[RD_CTL_MAX];
extern u32 rd_focus;

static inline void rd_state_reset(void) {
    for (int i = 0; i < RD_CTL_MAX; i++) rd_ctls[i].node = 0;
    rd_focus = 0;
    rd_ntoggled = 0;
}

static inline rd_ctl_t *rd_ctl_find(u32 node, int create) {
    rd_ctl_t *free_slot = 0;
    for (int i = 0; i < RD_CTL_MAX; i++) {
        if (rd_ctls[i].node == node) return &rd_ctls[i];
        if (!rd_ctls[i].node && !free_slot) free_slot = &rd_ctls[i];
    }
    if (create && free_slot) { css_zero(free_slot, sizeof(*free_slot)); free_slot->node = node; return free_slot; }
    return 0;
}

/* the current text of an <input>/<textarea>: what the user typed, else the markup's value */
const u8 *rd_ctl_text(u32 node, u32 *len);
static inline int rd_ctl_is_checked(u32 node) {
    rd_ctl_t *s = rd_ctl_find(node, 0);
    if (s && (s->flags & 2)) return s->checked;
    return dom_has_attr(node, AT_CHECKED);
}
static inline void rd_ctl_set_checked(u32 node, int on) {
    rd_ctl_t *s = rd_ctl_find(node, 1);
    if (!s) return;
    s->checked = (u8)on; s->flags |= 2;
}

/* <select>: the option that is showing */
u32 rd_select_option(u32 sel);
void rd_select_next(u32 sel);

/* clicking a text field: it gets the keyboard, and its markup value becomes editable text */
static inline void rd_ctl_focus(u32 node) {
    rd_focus = node;
    rd_ctl_t *s = rd_ctl_find(node, 1);
    if (s && !(s->flags & 1)) {
        u32 n; const u8 *t = rd_ctl_text(node, &n);
        if (n > RD_CTL_TEXT - 4) n = RD_CTL_TEXT - 4;
        for (u32 i = 0; i < n; i++) s->text[i] = (char)t[i];
        s->len = (int)n; s->flags |= 1;
    }
}

/* Keys for the focused field. Returns: 0 = nothing happened, 1 = redraw, 2 = Enter (submit the form).
 * `ch` is an ASCII byte; for a Hangul syllable pass its three UTF-8 bytes through rd_ctl_put_bytes. */
static inline int rd_ctl_put_bytes(const u8 *b, int n) {
    rd_ctl_t *s = rd_focus ? rd_ctl_find(rd_focus, 0) : 0;
    if (!s || s->len + n >= RD_CTL_TEXT - 1) return 0;
    for (int i = 0; i < n; i++) s->text[s->len++] = (char)b[i];
    return 1;
}
int rd_ctl_key(int ch);

/* ============================================================
 * painting
 * ============================================================ */
static inline u32 rp_c(u32 rgb) { return RD_COLOR(rgb & 0xFFFFFF); }

/* Paints the document into the screen rectangle (vx,vy,vw,vh), scrolled down by scroll_y pixels. */
void rd_paint(int vx, int vy, int vw, int vh, int scroll_y);

/* ============================================================
 * hit testing
 * ============================================================ */
#define HIT_NONE 0
#define HIT_LINK 1
#define HIT_CTL  2
#define HIT_TOGGLE 3
/* (x,y) in document coordinates. Returns what is there and puts the element in *node. */
int rd_hit(int x, int y, u32 *node);

/* ============================================================
 * forms
 * ============================================================ */
static inline u32 rd_find_form(u32 node) {
    for (u32 p = RD_NODES[node].parent; p; p = RD_NODES[p].parent) if (RD_NODES[p].tag == TG_FORM) return p;
    return 0;
}

/* True when the page on screen is NOT the whole page: the DOM arena or text pool filled up (parsing stopped), the
 * layout item table filled up (the rest of the page was not laid out), or the stylesheet had rules/matches
 * dropped. None of these overran a buffer, but each used to produce a different-looking page with nothing to say so;
 * the browser now shows a notice. */
static inline int rd_page_incomplete(void) {
    return dom_truncated || L.full || css_overflowed;
}

/* Set whenever the encoder had to DROP anything for lack of room. It used to just stop writing, so a long
 * form value produced a shortened query that was sent as if it were the whole form (and a %XX escape that did
 * not fit was skipped while later plain characters still were written, silently reordering the data).
 * rd_form_query() clears it first; the submit code refuses to send when it is set. */
extern int rd_query_overflow;

int rd_urlenc(char *out, int o, int cap, const u8 *s, u32 n);

static inline int rd_query_add(char *out, int o, int cap, const u8 *name, u32 nl, const u8 *val, u32 vl) {
    if (rd_query_overflow) return o;
    if (o > 0) { if (o + 1 < cap) out[o++] = '&'; else { rd_query_overflow = 1; return o; } }
    o = rd_urlenc(out, o, cap, name, nl);
    if (rd_query_overflow) return o;
    if (o + 1 < cap) out[o++] = '='; else { rd_query_overflow = 1; return o; }
    return rd_urlenc(out, o, cap, val, vl);
}

int rd_query_walk(u32 form, u32 node, u32 submitter, char *out, int o, int cap);
/* the urlencoded name=value&... string for `form`; `submitter` is the button that was pressed (0 = Enter in a field) */
static inline int rd_form_query(u32 form, u32 submitter, char *out, int cap) {
    rd_query_overflow = 0;
    int o = rd_query_walk(form, form, submitter, out, 0, cap);
    out[o] = 0;
    return o;
}

/* radio groups: ticking one unticks the others that share its name (inside the same form, or the whole page) */
void rd_radio_select(u32 node);

/* ============================================================
 * loading & layout
 * ============================================================ */
extern int rd_laid_w;
extern int rd_laid_h;

static inline void rd_after_parse(void) {
    L.pool_mark = dom_pool_len;
    L.n = 0; L.doc_h = 0; L.canvas_bg = 0xFFFFFF;
    rd_state_reset();
    rd_laid_w = -1;
}
static inline void rd_load_html(const u8 *h, u32 len) { img_cache_flush(); dom_parse(h, len); rd_after_parse(); }

/* plain text: one <pre> that wraps */
void rd_load_plain(const u8 *h, u32 len);

/* a little status page: a heading and up to two paragraphs (all text is escaped) */
void rd_load_message(const char *title, const char *l1, const char *l2);

/* (Re)lays the page out if the width changed or `force`. Returns the document height in pixels. */
static inline int rd_relayout(int vw, int vh, int force) {
    if (!force && vw == rd_laid_w && vh == rd_laid_h && rd_kern == (u8)(font_kerning != 0)) return L.doc_h;     /* (Settings > Text > Kerning flipped: lay out again) */
    rd_laid_w = vw; rd_laid_h = vh;
    return rd_layout(vw, vh);
}
static inline void rd_invalidate(void) { rd_laid_w = -1; }

#endif
