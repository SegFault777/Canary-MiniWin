/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef LAYOUT_H
#define LAYOUT_H
#include "kernel/types.h"
#include "web/dom.h"
#include "web/css.h"
#include "gfx/img.h"
#include "font_latin_data.h"      /* the built-in 11-pixel Latin table the page is painted from ... */
#include "gfx/font/font_kern.h"             /* ... and the kerning arithmetic that measures it (shared with font.h) */

/* ============================================================
 * layout.h -- the back half of MiniWeb's HTML5 engine: a styled tree
 * goes in, a flat DISPLAY LIST of pixel-positioned things to paint
 * comes out (rectangles, text runs, bullets, image placeholders,
 * form controls). render.h paints that list and answers "what is under
 * the mouse"; nothing here touches the screen, so a host-side test can
 * run the whole thing and dump pictures.
 *
 * WHAT IT LAYS OUT:
 *   - block formatting: margins (with sibling and parent/child collapsing),
 *     padding, borders, widths (auto / px / % / min / max / auto-margin
 *     centering), backgrounds, lists with markers, <hr>, <pre>
 *   - inline formatting: a line builder that wraps words, keeps glued
 *     inline pieces together, aligns baselines (sub/sup/top/middle/
 *     bottom too), honours text-align, text-indent, white-space, <br>
 *   - atomic inline boxes: inline-block, <img>, <input>, <button>,
 *     <select>, <textarea>, <svg>, ...  (images are placeholder boxes with
 *     their alt text: this engine fetches one resource per page, the page)
 *   - tables (auto layout with colspan/rowspan, cellspacing/padding,
 *     collapsed borders, captions), flexbox (row/column, wrap, grow/
 *     shrink, justify-content, align-items, gap) and a basic grid
 *     (grid-template-columns with px / fr / % / repeat() / auto-fit)
 *   - <details>/<summary> that actually open and close
 *
 * WHAT IT DOESN'T: floats (a float becomes an inline-block, which is
 * right for the navigation bars floats are used for and wrong for text
 * wrapping around a picture), absolute/fixed positioning (laid out in
 * flow), z-index, transforms, generated content, background images.
 *
 * COORDINATES: document pixels, y grows downward, x from the left edge
 * of the viewport. A fragment of a line is laid out at its own (0,0) and
 * translated into place when the line is finished -- which is also what
 * lets a line re-wrap by simply moving the tail fragments.
 * ============================================================ */

#ifndef RD_ITEMS
#define RD_ITEM_MAX    MW_RD_ITEM_MAX
#define RD_FRAG_MAX    MW_RD_FRAG_MAX
#define RD_SCRATCH_SZ  MW_RD_SCRATCH_SIZE
#define RD_ITEMS   ((rd_item_t *)MW_RD_ITEMS_ADDR)
#define RD_FRAGS   ((rd_frag_t *)MW_RD_FRAGS_ADDR)
#define RD_SCRATCH ((u8 *)MW_RD_SCRATCH_ADDR)
#endif

enum { DL_NONE = 0, DL_RECT, DL_TEXT, DL_BULLET, DL_IMG, DL_CTL, DL_RING, DL_CLIP, DL_CLIP_END };   /* DL_CLIP: x,y,w,h = clip rectangle until the matching DL_CLIP_END (overflow: hidden) */
/* DL_RECT extras: aux = corner radius in px (255 = as round as it goes), flags = RF_GRAD_V / RF_GRAD_H with color2 the end colour.
 * DL_RING: a rounded border -- aux = radius, cell = border width, color = border colour, x/y/w/h = the border box. */
#define RF_GRAD_V 1
#define RF_GRAD_H 2
#define TF_BOLD    1
#define TF_ITALIC  2
#define TF_UNDER   4
#define TF_STRIKE  8
#define TF_UPPER   16
#define TF_LOWER   32
#define TF_CAP     64
#define TF_PRE     128           /* whitespace in the run is literal (no collapsing) */

enum { CTL_TEXT = 1, CTL_PASSWORD, CTL_BUTTON, CTL_CHECK, CTL_RADIO, CTL_SELECT, CTL_TEXTAREA };
enum { BUL_DISC = 1, BUL_CIRCLE, BUL_SQUARE, BUL_RIGHT, BUL_DOWN };

typedef struct {
    u8 kind, flags, cell, aux;
    int y;
    short x, w, h;
    u16 len;
    u32 color, color2;           /* text/rect/bullet colour; text: background behind the run (CSS_NOCOLOR = none) */
    u32 off;                     /* text/alt text: pool offset of the first byte */
    u32 ref;                     /* the <a> this belongs to (link), or the form control's node */
} rd_item_t;                     /* 32 bytes */

typedef struct {
    int item0, item1;            /* the display-list items this fragment owns */
    short x, w, h, asc;          /* x relative to the line's left edge */
    u8 valign, brk, kind, pad;   /* brk: a line may break just before this fragment */
} rd_frag_t;

typedef struct {
    u32 n;
    int full;
    u32 link;                    /* the open <a href> (0 = none): stamped onto every item emitted inside it */
    int mark_item;               /* a list marker waiting for its line, or -1 */
    int mark_cell;
    int doc_h, doc_w;
    u32 canvas_bg;
    u32 scratch_top;
    u32 pool_mark;               /* pool length to restore before each layout (markers are appended there) */
    int depth;
    int last_w;                  /* outer width (margins included) of the table lay_table just finished */
    rd_item_t dummy;
} rd_layout_t;
extern rd_layout_t L;

#define RD_MAX_DEPTH 90

/* ---------- display list ---------- */
static inline rd_item_t *dl_new(void) {
    if (L.n >= RD_ITEM_MAX) { L.full = 1; L.dummy.kind = 0; return &L.dummy; }
    rd_item_t *it = &RD_ITEMS[L.n++];
    css_zero(it, sizeof(*it));
    return it;
}
static inline void dl_translate(int i0, int i1, int dx, int dy) {
    for (int i = i0; i < i1 && i < (int)L.n; i++) { RD_ITEMS[i].x = (short)(RD_ITEMS[i].x + dx); RD_ITEMS[i].y += dy; }
}
static inline void dl_rect(int x, int y, int w, int h, u32 color) {
    if (w <= 0 || h <= 0 || color == CSS_NOCOLOR) return;
    rd_item_t *it = dl_new();
    it->kind = DL_RECT; it->x = (short)x; it->y = y; it->w = (short)w; it->h = (short)h; it->color = color; it->ref = L.link;
}

static inline u32 col_light(u32 c) { u32 r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255; return ((r + (255 - r) * 3 / 4) << 16) | ((g + (255 - g) * 3 / 4) << 8) | (b + (255 - b) * 3 / 4); }
static inline u32 col_dark(u32 c) { u32 r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255; return ((r / 2) << 16) | ((g / 2) << 8) | (b / 2); }

/* A box's background and border strips are painted BEFORE its content but can only be sized AFTER it, so the
 * slots are reserved up front (kind 0 = painter ignores them) and filled in once the height is known. */
typedef struct { int base, n; } dl_box_t;
static inline int st_has_border(const css_style_t *st) { return st->bw[0] || st->bw[1] || st->bw[2] || st->bw[3]; }
/* a border that can be drawn as one rounded ring: all four sides alike */
static inline int st_border_uniform(const css_style_t *st) {
    return st->bw[0] == st->bw[1] && st->bw[1] == st->bw[2] && st->bw[2] == st->bw[3] &&
           st->bcolor[0] == st->bcolor[1] && st->bcolor[1] == st->bcolor[2] && st->bcolor[2] == st->bcolor[3] &&
           st->bstyle[0] == st->bstyle[1] && st->bstyle[1] == st->bstyle[2] && st->bstyle[2] == st->bstyle[3] &&
           (st->bstyle[0] == BS_SOLID || st->bstyle[0] == BS_DASHED || st->bstyle[0] == BS_DOTTED || st->bstyle[0] == BS_DOUBLE);
}
static inline int st_radius(const css_style_t *st) {         /* the radius that can actually be drawn: only with no border or an even one */
    if (!st->radius) return 0;
    return (!st_has_border(st) || st_border_uniform(st)) ? st->radius : 0;
}
static inline int st_shadow_slots(const css_style_t *st) { return st->sh_color == CSS_NOCOLOR ? 0 : (st->sh_blur ? 2 : 1); }
static inline dl_box_t dl_box_reserve(const css_style_t *st) {
    dl_box_t b; b.base = (int)L.n; b.n = 0;
    int want = st_shadow_slots(st) + (st->bg != CSS_NOCOLOR ? 1 : 0);
    for (int i = 0; i < 4; i++) if (st->bw[i]) want++;
    for (int i = 0; i < want; i++) { rd_item_t *it = dl_new(); it->kind = DL_NONE; }
    b.n = want;
    return b;
}

/* ---------- vertical margin arithmetic ---------- */
static inline int mcombine(int a, int b) {                 /* CSS margin collapsing: both positive -> max; both negative -> min; else sum */
    if (a >= 0 && b >= 0) return a > b ? a : b;
    if (a < 0 && b < 0) return a < b ? a : b;
    return a + b;
}

/* ---------- the layout cursor of one block container ---------- */
typedef struct { int x, w, y, pend; } lbox_t;

/* ---------- text metrics ---------- */
static inline int st_line_height(const css_style_t *st) {
    int c = st->cell, lh;
    if (st->lh_mode == 1) lh = st->lh;
    else if (st->lh_mode == 2) {
        int px = (st->fpx * CSS_ZOOM_NUM + CSS_ZOOM_DEN / 2) / CSS_ZOOM_DEN;
        lh = (px * st->lh + 50) / 100;
    } else lh = (c * 5 + 3) / 4;
    if (lh < c + 2) lh = c + 2;
    return lh;
}
static inline int st_asc(const css_style_t *st, int lh) { return (lh - st->cell) / 2 + (st->cell * 9) / 11; }

/* number of glyph cells in t[0..n): ASCII = 1 byte per cell, Hangul = 3 bytes per cell */
static inline u32 txt_cells(const u8 *t, u32 n) {
    u32 c = 0;
    for (u32 i = 0; i < n; i++) { if (t[i] >= 0xE0) i += 2; c++; }
    return c;
}

/* ---- kerned text (1.1-alpha-14) ----
 * Page text is laid out and drawn with the same kerned advances as the rest of the UI (font_adv() + font_kern(), scaled to the run's cell
 * size) instead of one full cell per letter. ONE rule serves layout (word widths, the space between words, breaking an over-long word,
 * merging neighbouring words, intrinsic widths) and drawing (rp_text_run), so what is measured is exactly what is painted.
 * White-space: pre / pre-wrap runs (code blocks, ASCII tables) stay on the fixed cell grid so their columns still line up, and so do
 * Hangul (a full cell) and form controls. rd_kern is the Kerning setting AS IT WAS when the page was laid out (rd_layout() takes it), so
 * flipping Settings > Text > Kerning re-lays the page out and a stale layout can never be drawn with the other rule. */
extern u8 rd_kern;
#define TXT_KERNED(flags) (rd_kern && !((flags) & TF_PRE))
#define WK_CELL 11                                           /* the engine always paints from the built-in 11-pixel table (rp_latin) */
static inline const u16 *wk_glyph(char c) {
    int i = (int)(unsigned char)c - FONT_LATIN_FIRST_CP;
    return (i < 0 || i >= FONT_LATIN_COUNT) ? 0 : font_latin[i];
}
static inline int txt_scale(int v, int cell) {              /* v pixels of the 11-px font at `cell` (signed: a kern is negative) */
    if (cell == WK_CELL) return v;
    return v < 0 ? -((-v * cell + WK_CELL / 2) / WK_CELL) : (v * cell + WK_CELL / 2) / WK_CELL;
}
/* the letter the renderer will actually paint for source byte b (text-transform) */
static inline u8 txt_xf(u8 b, u8 flags, int first) {
    if (flags & TF_UPPER) { if (b >= 'a' && b <= 'z') b = (u8)(b - 32); }
    else if (flags & TF_LOWER) { if (b >= 'A' && b <= 'Z') b = (u8)(b + 32); }
    else if ((flags & TF_CAP) && first) { if (b >= 'a' && b <= 'z') b = (u8)(b - 32); }
    return b;
}
/* how far the pen moves after painting letter c when the next painted letter is nxt (0 = none / not a letter) */
static inline int txt_adv(u8 c, u8 nxt, int cell, int bold) {
    int a = fkx_adv(wk_glyph((char)c), (char)c, WK_CELL);
    if (nxt) a += fkx_kern(wk_glyph((char)c), wk_glyph((char)nxt), WK_CELL);
    return txt_scale(a, cell) + (bold ? 1 : 0);              /* bold repeats every pixel one to the right: keep the gap */
}
static inline int txt_space(int cell) { return txt_scale(fkx_adv(wk_glyph(' '), ' ', WK_CELL), cell); }
/* the width of one word t[0..n) (no whitespace inside) painted kerned */
int txt_wk(const u8 *t, u32 n, int cell, u8 flags);
/* the text flags a style implies (for the intrinsic-width pass, which has no txt_ctx_t) */
static inline u8 st_tflags(const css_style_t *st) {
    u8 f = 0;
    if (st->flags & SF_BOLD) f |= TF_BOLD;
    if (st->text_transform == TT_UPPER) f |= TF_UPPER; else if (st->text_transform == TT_LOWER) f |= TF_LOWER; else if (st->text_transform == TT_CAP) f |= TF_CAP;
    if (st->white_space == WS_PRE || st->white_space == WS_PRE_WRAP) f |= TF_PRE;
    return f;
}

/* ============================================================
 * the line builder
 * ============================================================ */
typedef struct {
    int x0, w;                   /* the line box: left edge (doc px) and width */
    int pen;                     /* where the next fragment goes, relative to x0 */
    int line_y;                  /* top of the line being built (set when its first fragment arrives) */
    int fbase, nf;               /* this builder's slice of the fragment stack */
    int space;                   /* collapsible whitespace is pending before the next thing */
    int first_line;
    int indent;
    int strut_h, strut_asc;
    u8 text_align, active;
    lbox_t *cur;                 /* the block cursor the finished lines advance */
} lb_t;
extern lb_t LB;

#define FR(i) (RD_FRAGS[LB.fbase + (i)])

static inline void lb_begin_line(void) {                    /* first fragment of a new line: apply the pending margin */
    if (LB.nf == 0 && !LB.active) {
        LB.cur->y += LB.cur->pend; LB.cur->pend = 0;
        LB.line_y = LB.cur->y;
        LB.active = 1;
        LB.pen = LB.first_line ? LB.indent : 0;
    }
}

/* Finalizes fragments [0,n) of this builder: vertical metrics, text-align, translation into place, merging.
 * `total` is how many fragments exist (the ones in [n,total) are still waiting; their item indices are fixed up).
 * cur->y advances past the line. Returns the number of display-list items removed by merging. */
int lb_finish(int n, int total);

/* finish the whole line */
static inline void lb_flush(void) { if (LB.nf > 0) { int n = LB.nf; LB.nf = 0; lb_finish(n, n); } }

/* Places a prepared fragment: its items are already at the end of the display list (from `item0`), at
 * fragment-local coordinates. gap = the space that precedes it if it follows something on this line. */
void lb_add(int item0, int w, int h, int asc, int valign, int gap, int may_break, int kind);

/* an empty line (a <br> with nothing before it, or a blank line in <pre>) */
static inline void lb_empty_line(void) {
    lb_begin_line();
    lb_finish(0, 0);
}
static inline void lb_br(void) {
    if (LB.nf > 0) { int n = LB.nf; LB.nf = 0; lb_finish(n, n); }
    else lb_empty_line();
}

/* ============================================================
 * helpers
 * ============================================================ */
static inline int rs(css_len_t l, int base) { return css_len_is_auto(l) ? 0 : css_len_resolve(l, base); }
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }

/* <details> state: which ones the user flipped from what the markup says (a short list -- nobody opens 32 at once) */
#define RD_TOGGLE_MAX 32
extern u32 rd_toggled[RD_TOGGLE_MAX];
extern int rd_ntoggled;
static inline int rd_is_toggled(u32 node) { for (int i = 0; i < rd_ntoggled; i++) if (rd_toggled[i] == node) return 1; return 0; }
static inline void rd_toggle_flip(u32 node) {
    for (int i = 0; i < rd_ntoggled; i++) if (rd_toggled[i] == node) { rd_toggled[i] = rd_toggled[--rd_ntoggled]; return; }
    if (rd_ntoggled < RD_TOGGLE_MAX) rd_toggled[rd_ntoggled++] = node;
}
static inline int rd_node_open(u32 node) {
    int o = dom_has_attr(node, AT_OPEN);
    if (rd_is_toggled(node)) o = !o;
    return o;
}

static inline int lay_is_block_display(int d) {
    return d == DISP_BLOCK || d == DISP_LIST_ITEM || d == DISP_TABLE || d == DISP_FLEX || d == DISP_GRID ||
           d == DISP_TABLE_ROW || d == DISP_TABLE_CELL || d == DISP_TABLE_GROUP || d == DISP_TABLE_CAPTION;
}

/* ============================================================
 * replaced elements and form controls: their sizes
 * ============================================================ */
enum { RK_NONE = 0, RK_IMG, RK_CTL, RK_EMPTY };

static inline int lay_input_kind(u32 node) {
    u32 tl; const u8 *t = dom_attr(node, AT_TYPE, &tl);
    if (!t || tl == 0) return CTL_TEXT;
    if (css_kw(t, tl, "password")) return CTL_PASSWORD;
    if (css_kw(t, tl, "submit") || css_kw(t, tl, "button") || css_kw(t, tl, "reset") || css_kw(t, tl, "image") || css_kw(t, tl, "file")) return CTL_BUTTON;
    if (css_kw(t, tl, "checkbox")) return CTL_CHECK;
    if (css_kw(t, tl, "radio")) return CTL_RADIO;
    return CTL_TEXT;
}
static inline int lay_attr_int(u32 node, u32 id, int dflt) {
    u32 l; const u8 *v = dom_attr(node, id, &l);
    int x;
    if (v && css_num(v, l, &x) && x > 0) return x / 100;
    return dflt;
}
/* a numeric attribute x100 (progress/meter), or dflt when absent or not a number */
static inline int lay_attr_num100(u32 node, u32 id, int dflt) {
    u32 l; const u8 *v = dom_attr(node, id, &l);
    int x;
    if (v && css_num(v, l, &x)) return x;
    return dflt;
}
/* text of an element's descendants, measured in cells (used for <option> labels) */
u32 lay_text_cells(u32 node);
static inline u32 lay_select_cells(u32 node) {
    u32 best = 0;
    for (u32 c = RD_NODES[node].first; c; c = RD_NODES[c].next) {
        if (RD_NODES[c].tag == TG_OPTION) { u32 k = lay_text_cells(c); if (k > best) best = k; }
        else if (RD_NODES[c].tag == TG_OPTGROUP) { u32 k = lay_select_cells(c); if (k > best) best = k; }
    }
    return best;
}

/* cache slot + 1 of the decoded picture of an <img>, or 0 */
static inline int lay_img_slot(u32 node) {
    u32 sl; const u8 *src = dom_attr(node, AT_SRC, &sl);
    if (!src) return 0;
    return img_for_src((u32)(src - RD_POOL), src, sl);
}

/* ============================================================
 * text
 * ============================================================ */
typedef struct { int cell, lh, asc, valign; u8 flags; u32 color, bg; int visible; } txt_ctx_t;

void lay_make_ctx(const css_style_t *st, txt_ctx_t *x);

/* one chunk of text as a fragment */
static inline void lay_put_text(const txt_ctx_t *x, u32 off, u32 nb, u32 cells, int gap_cells, int may_break) {
    int kern = TXT_KERNED(x->flags);
    int w = kern ? txt_wk(RD_POOL + off, nb, x->cell, x->flags) : (int)cells * x->cell;
    int i0 = (int)L.n;
    rd_item_t *it = dl_new();
    it->kind = x->visible ? DL_TEXT : DL_NONE; it->w = (short)w; it->h = (short)x->lh; it->len = (u16)nb; it->off = off;
    it->cell = (u8)x->cell; it->flags = x->flags; it->color = x->color; it->color2 = x->bg; it->ref = L.link;
    lb_add(i0, w, x->lh, x->asc, x->valign, gap_cells * (kern ? txt_space(x->cell) : x->cell), may_break, 0);
}

/* ============================================================
 * list markers
 * ============================================================ */
static inline void lay_roman(u32 v, int upper, char *out, u32 *len) {
    static const struct { int v; const char *s; } t[] = { {1000,"m"},{900,"cm"},{500,"d"},{400,"cd"},{100,"c"},{90,"xc"},{50,"l"},{40,"xl"},{10,"x"},{9,"ix"},{5,"v"},{4,"iv"},{1,"i"} };
    u32 o = 0;
    if (v == 0 || v > 3999) { out[o++] = '0' + (v % 10); *len = o; return; }
    for (unsigned k = 0; k < sizeof(t) / sizeof(t[0]); k++)
        while ((int)v >= t[k].v) { for (const char *p = t[k].s; *p; p++) out[o++] = upper ? (char)(*p - 32) : *p; v -= (u32)t[k].v; }
    *len = o;
}

/* ============================================================
 * generated content: ::before / ::after, `content`, counters, quotes
 *
 * Before each layout (if any rule asked for it) one walk over the document in tree order does the part that needs document
 * order: counter-reset / counter-increment, and turning every `content` value into the final bytes (attr(), counter(),
 * quotes...). What it finds goes into a small table keyed by the owning element. During layout lay_children() looks the
 * owner up and lays the generated boxes out as if they were its first and last child.
 *
 * The boxes are made-up element nodes allocated past the end of the real DOM and given back when the layout is done (see
 * rd_layout); they are not linked into the owner's child chain, so nothing else ever sees them.
 * ============================================================ */
#define PE_MAX 400
typedef struct { u32 owner; u32 node[2]; u8 has[2], pad[2]; } rd_pe_t;      /* [0] = ::before, [1] = ::after */
extern rd_pe_t PE_TAB[PE_MAX];
extern u32 pe_n;
extern u16 pe_idx[1024];

static inline u32 pe_hash(u32 owner) { return (owner * 2654435761u) >> 22; }
static inline rd_pe_t *pe_find(u32 owner) {
    if (!pe_n) return 0;
    for (u32 k = 0, h = pe_hash(owner); k < 1024; k++) {
        u16 e = pe_idx[(h + k) & 1023];
        if (!e) return 0;
        if (PE_TAB[e - 1].owner == owner) return &PE_TAB[e - 1];
    }
    return 0;
}
static inline rd_pe_t *pe_add(u32 owner) {
    rd_pe_t *old = pe_find(owner);
    if (old) return old;
    if (pe_n >= PE_MAX) return 0;
    rd_pe_t *e = &PE_TAB[pe_n++];
    e->owner = owner; e->node[0] = e->node[1] = 0; e->has[0] = e->has[1] = 0;
    for (u32 k = 0, h = pe_hash(owner); k < 1024; k++) if (!pe_idx[(h + k) & 1023]) { pe_idx[(h + k) & 1023] = (u16)pe_n; break; }
    return e;
}

/* ---- counters ---- */
#define CN_MAX 128
extern u32 cn_name[CN_MAX]; extern int cn_val[CN_MAX]; extern u16 cn_lvl[CN_MAX]; extern u32 cn_n;

static inline void cn_instantiate(u32 h, int val, int lvl) {
    for (u32 i = 0; i < cn_n; i++) if (cn_name[i] == h && cn_lvl[i] == lvl) { cn_val[i] = val; return; }   /* a sibling's counter of that name is replaced */
    if (cn_n < CN_MAX) { cn_name[cn_n] = h; cn_val[cn_n] = val; cn_lvl[cn_n] = (u16)lvl; cn_n++; }
}
static inline void cn_increment(u32 h, int by, int lvl) {
    for (int i = (int)cn_n - 1; i >= 0; i--) if (cn_name[i] == h) { cn_val[i] += by; return; }
    cn_instantiate(h, by, lvl);                                               /* no such counter in scope: counter-increment makes one, starting at 0 */
}
static inline void cn_leave(int depth) { while (cn_n && cn_lvl[cn_n - 1] > depth) cn_n--; }

static inline int cn_get(u32 h) {
    for (int i = (int)cn_n - 1; i >= 0; i--) if (cn_name[i] == h) return cn_val[i];
    return 0;
}

static inline int cn_style_kw(const u8 *s, u32 n) {
    if (css_kw(s, n, "decimal-leading-zero")) return -1;
    int x = css_list_style_kw(s, n);
    return x < 0 ? LS_DECIMAL : x;
}

/* ============================================================
 * intrinsic (min-content / max-content) widths
 * ============================================================ */
typedef struct { int mn, mx, line, run; } intr_t;
static inline void intr_flush(intr_t *a) {
    if (a->line > a->mx) a->mx = a->line;
    if (a->run > a->mn) a->mn = a->run;
    a->line = 0; a->run = 0;
}

static inline void lay_box_extras(const css_style_t *st, int base, int *left, int *right) {
    int ml = rs(st->margin[3], base), mr = rs(st->margin[1], base);
    *left = ml + rs(st->padding[3], base) + st->bw[3];
    *right = mr + rs(st->padding[1], base) + st->bw[1];
}

void intr_node(u32 node, const css_style_t *pst, intr_t *a, int base);

static inline void intr_children(u32 parent, const css_style_t *pst, intr_t *a, int base) {
    if (L.depth > RD_MAX_DEPTH) return;
    L.depth++;
    int only_summary = (RD_NODES[parent].tag == TG_DETAILS && !rd_node_open(parent));
    for (u32 c = RD_NODES[parent].first; c; c = RD_NODES[c].next) {
        if (only_summary && RD_NODES[c].tag != TG_SUMMARY) continue;
        intr_node(c, pst, a, base);
    }
    L.depth--;
}


static inline int st_height_decl(const css_style_t *st) { return (!css_len_is_auto(st->height) && st->height.pct == 0) ? st->height.px : -1; }

/* applies min-/max-width (content box) to a width */
static inline int lay_clamp_w(const css_style_t *st, int w, int base, int hor) {
    if (!css_len_is_auto(st->maxw)) { int m = css_len_resolve(st->maxw, base); if (st->box_sizing_border) m -= hor; if (w > m) w = m; }
    if (!css_len_is_auto(st->minw)) { int m = css_len_resolve(st->minw, base); if (st->box_sizing_border) m -= hor; if (w < m) w = m; }
    return w < 0 ? 0 : w;
}

/* a zero-height-ish fragment that only moves the pen (inline padding / margin / border), optionally painted with the element's background */
static inline void lay_spacer(const css_style_t *st, int w, int with_gap, int start) {
    if (w <= 0) return;
    txt_ctx_t x; lay_make_ctx(st, &x);
    int i0 = (int)L.n;
    if (x.bg != CSS_NOCOLOR && x.visible) dl_rect(0, 0, w, x.lh, x.bg);
    lb_add(i0, w, x.lh, x.asc, x.valign, with_gap ? st->cell : 0, start, 2);
}

void lay_inline_elem(u32 node, const css_style_t *st, const css_style_t *pst);
void lay_block(u32 node, const css_style_t *st, lbox_t *pc);

static inline void lay_inline_child(u32 c, const css_style_t *st) {         /* one element child of an inline element */
    css_style_t cs; css_compute(c, st, &cs);
    if (cs.display == DISP_NONE) return;
    if (lay_is_block_display(cs.display)) { lb_flush(); lay_block(c, &cs, LB.cur); }
    else lay_inline_elem(c, &cs, st);
}


typedef struct { u32 node; int sx, sy; u8 fixed, done; } rd_abs_t;
#define RD_ABS_MAX 24


/* ============================================================
 * scratch memory (a bump allocator that tables, flex and grid borrow from)
 * ============================================================ */
static inline void *lay_scratch(u32 bytes) {
    bytes = (bytes + 7u) & ~7u;
    if (L.scratch_top + bytes > (u32)RD_SCRATCH_SZ) return 0;
    void *p = RD_SCRATCH + L.scratch_top;
    L.scratch_top += bytes;
    return p;
}

static inline int lay_text_is_blank(u32 node) {
    rd_node_t *t = &RD_NODES[node];
    for (u32 i = 0; i < t->b; i++) if (!dom_is_ws(RD_POOL[t->a + i])) return 0;
    return 1;
}

/* ============================================================
 * flexbox
 * ============================================================ */
#define FX_MAX 96
typedef struct { u32 node; int base, mn, ex, grow, shrink, w, x, h, i0, i1, align, is_text; } fxitem_t;

/* ============================================================
 * grid (the useful 80%: column tracks, auto-placement, gaps)
 * ============================================================ */
#define GR_MAXT 24
enum { GK_PX = 0, GK_PCT, GK_FR, GK_AUTO };

/* ============================================================
 * tables
 * ============================================================ */
#define TB_MAXC   900
#define TB_MAXR   360
#define TB_MAXCOL 48

typedef struct {
    u32 node;
    short row, col, cs, rs, end_row, cmin, cmax, fixed, pct;
    int top, h, i0, i1;
    dl_box_t bx;
} tbcell_t;
typedef struct { u32 node, group; } tbrow_t;

static inline void tb_row_style(const css_style_t *tst, const tbrow_t *rw, css_style_t *rst) {
    if (rw->group) { css_style_t gs; css_compute(rw->group, tst, &gs); css_compute(rw->node, &gs, rst); }
    else css_compute(rw->node, tst, rst);
}

/* ============================================================
 * the whole document
 * ============================================================ */
/* Lays out the parsed document for a viewport `vw` pixels wide. Returns the document height. */
int rd_layout(int vw, int vh);

#endif
