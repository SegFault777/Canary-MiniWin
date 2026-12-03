/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef CSS_H
#define CSS_H
#include "kernel/types.h"
#include "web/dom.h"

/* ============================================================
 * css.h -- the middle of MiniWeb's HTML5 engine: stylesheets in,
 * "what does this element look like" out.
 *
 *   PARSING   <style> blocks, the built-in user-agent sheet, and style=""
 *             attributes: rules, selector lists, declarations, !important,
 *             @media (min/max-width, screen/print, prefers-color-scheme),
 *             @supports/@layer (looked inside, not evaluated), custom
 *             properties on :root/html/body with var(--x, fallback), and
 *             calc()/min()/max()/clamp() in the sizes people actually write.
 *   SELECTORS type, *, .class, #id, [attr], [attr=v] [~=] [|=] [^=] [$=] [*=],
 *             descendant, >, +, ~, :first-child :last-child :only-child
 *             :nth-child(odd|even|an+b) :not(simple) :root :empty :link
 *             :checked :disabled. The dynamic ones (:hover :focus :active
 *             :visited) and every ::pseudo-element simply never match --
 *             a static page has no pointer to hover with, and no
 *             generated content to put before or after.
 *   CASCADE   UA sheet < presentational attributes (<font color>,
 *             bgcolor, cellpadding...) < author rules by specificity and
 *             source order < style="" ; !important flips that order.
 *   UNITS     everything is converted to DEVICE pixels at the moment it is
 *             parsed. The browser runs at a 11/16 "zoom": 16 CSS px of body
 *             text is exactly one 11x11 glyph cell, so a 960px-wide site
 *             design fits a 640px screen the way it would in a browser
 *             zoomed out to 69%. Percentages stay percentages until layout.
 *
 * No malloc: rules, selector compounds and declarations live in fixed
 * arrays (kernel: memmap.h, host tests: plain arrays).
 * ============================================================ */

#ifndef RD_CSS_RULES
#define RD_CSS_RULE_MAX  MW_RD_CSS_RULE_MAX
#define RD_CSS_COMP_MAX  MW_RD_CSS_COMP_MAX
#define RD_CSS_DECL_MAX  MW_RD_CSS_DECL_MAX
#define RD_CSS_RULES ((css_rule_t *)MW_RD_CSS_RULES_ADDR)
#define RD_CSS_COMPS ((css_comp_t *)MW_RD_CSS_COMPS_ADDR)
#define RD_CSS_DECLS ((css_decl_t *)MW_RD_CSS_DECLS_ADDR)
#endif

/* ---------- the zoom: CSS px -> device px ---------- */
#define CSS_ZOOM_NUM 11
#define CSS_ZOOM_DEN 16
#define CSS_BASE_FONT_PX 16            /* the initial `medium` font size, in CSS px */
#define CSS_MIN_CELL 11                /* the smallest glyph cell we own */
#define CSS_MAX_CELL 66

extern int css_viewport_w;
extern int css_viewport_h;

/* ---------- lengths ---------- */
#define CSS_AUTO 0x7FFF
typedef struct { short px; short pct; } css_len_t;       /* value = px + pct/10 percent of the containing width; pct==CSS_AUTO -> auto */
static inline css_len_t css_len_px(int px) { css_len_t l; l.px = (short)(px > 32000 ? 32000 : px < -32000 ? -32000 : px); l.pct = 0; return l; }
static inline css_len_t css_len_auto(void) { css_len_t l; l.px = 0; l.pct = CSS_AUTO; return l; }
static inline int css_len_is_auto(css_len_t l) { return l.pct == CSS_AUTO; }
/* resolves against the containing block's width `base` */
static inline int css_len_resolve(css_len_t l, int base) {
    if (l.pct == CSS_AUTO) return 0;
    if (base > 20000) base = 20000; else if (base < -20000) base = -20000;
    int v = l.px + (base * (int)l.pct) / 1000;
    return v > 20000 ? 20000 : v < -20000 ? -20000 : v;
}

/* ---------- colors: 0x00RRGGBB, or CSS_NOCOLOR for transparent ---------- */
#define CSS_NOCOLOR   0x80000000u
#define CSS_CURRENT   0x40000000u      /* "currentcolor", resolved while applying */

/* ---------- the computed style of one element ---------- */
enum { DISP_NONE = 0, DISP_INLINE, DISP_BLOCK, DISP_LIST_ITEM, DISP_INLINE_BLOCK, DISP_TABLE, DISP_INLINE_TABLE,
       DISP_TABLE_ROW, DISP_TABLE_CELL, DISP_TABLE_GROUP, DISP_TABLE_CAPTION, DISP_FLEX, DISP_INLINE_FLEX, DISP_GRID };
enum { TA_LEFT = 0, TA_CENTER, TA_RIGHT, TA_JUSTIFY };
enum { WS_NORMAL = 0, WS_NOWRAP, WS_PRE, WS_PRE_WRAP, WS_PRE_LINE };
enum { BS_NONE = 0, BS_SOLID, BS_DASHED, BS_DOTTED, BS_DOUBLE, BS_INSET, BS_OUTSET, BS_GROOVE, BS_RIDGE };
enum { VA_BASELINE = 0, VA_TOP, VA_MIDDLE, VA_BOTTOM, VA_SUB, VA_SUPER };
enum { LS_NONE = 0, LS_DISC, LS_CIRCLE, LS_SQUARE, LS_DECIMAL, LS_LOWER_ALPHA, LS_UPPER_ALPHA, LS_LOWER_ROMAN, LS_UPPER_ROMAN };
enum { TT_NONE = 0, TT_UPPER, TT_LOWER, TT_CAP };
enum { FD_ROW = 0, FD_COLUMN };
enum { JC_START = 0, JC_END, JC_CENTER, JC_BETWEEN, JC_AROUND, JC_EVENLY };
enum { AI_STRETCH = 0, AI_START, AI_END, AI_CENTER, AI_AUTO = 9 };
enum { POS_STATIC = 0, POS_RELATIVE, POS_ABSOLUTE, POS_FIXED };
#define SF_BOLD   1
#define SF_ITALIC 2
#define SF_UNDER  4
#define SF_STRIKE 8

typedef struct {
    u8 display, position, floating, clear;
    u8 text_align, valign, white_space, visibility;
    u8 text_transform, list_style, overflow_hidden, box_sizing_border;
    u8 flags, cell, border_collapse, hidden_text;
    u8 bstyle[4], bw[4];                 /* top, right, bottom, left */
    u8 flex_dir, flex_wrap, justify, align_items, align_self, order;
    u8 lh_mode;                          /* 0 normal, 1 = lh is px, 2 = lh is a factor x100 */
    u8 pad8;
    short fpx;                           /* font-size in CSS px (what `em` multiplies) */
    short lh;
    short gap_row, gap_col, spacing_x, spacing_y, text_indent;
    short flex_grow, flex_shrink;        /* x10 */
    u32 color, bg, bcolor[4];
    css_len_t margin[4], padding[4];
    css_len_t width, height, minw, maxw, minh, maxh, flex_basis;
    u32 gtc_off; u16 gtc_len;            /* grid-template-columns text (pool offset) */
    u16 vscope;                          /* the custom-property scope of this element (css_sc_*): inherited, see css_compute */
    u32 bg2, sh_color, backdrop;         /* gradient end colour; box-shadow colour; the colour behind this box (for opacity) */
    css_len_t off[4];                    /* top, right, bottom, left (position offsets; auto = not given) */
    short sh_dx, sh_dy;                  /* box-shadow offset */
    u8 sh_blur, radius, grad, alpha;     /* blur px; border-radius px (255 = as round as possible); 0 none / 1 vertical / 2 horizontal gradient; opacity 0..255 */
    u32 content_off, reset_off, incr_off;/* `content`, `counter-reset`, `counter-increment`: the value text (pool offset) -- turned into text by the generated-content pass */
    u16 content_len, reset_len, incr_len, aspect;   /* aspect-ratio x256 (0 = auto) */
    short zindex; u8 has_z, has_content;
    css_len_t tx, ty;                    /* transform: translate() */
    u8 has_tr, text_overflow, pad24[2];  /* text_overflow: 1 = ellipsis */
} css_style_t;

/* ---------- rules, compounds, declarations ---------- */
#define PS_FIRST     0x00000001u
#define PS_LAST      0x00000002u
#define PS_ONLY      0x00000004u
#define PS_ROOT      0x00000008u
#define PS_EMPTY     0x00000010u
#define PS_LINK      0x00000020u
#define PS_CHECKED   0x00000040u
#define PS_DISABLED  0x00000080u
#define PS_NTH       0x00000100u
#define PS_TFIRST    0x00000400u      /* :first-of-type  -- counted among siblings with the SAME tag, not all siblings */
#define PS_TLAST     0x00000800u
#define PS_TONLY     0x00001000u
#define PS_NTHT      0x00002000u      /* the an+b above counts same-tag siblings (nth-of-type) */
#define PS_NTHL      0x00004000u      /* ... and counts from the END (nth-last-child / nth-last-of-type) */
#define PS_GROUP     0x00008000u      /* the compound carries :is() / :where() / :not() / :has() groups (see grp) */
#define PS_ENABLED   0x00010000u
#define PS_PHSHOWN   0x00020000u      /* :placeholder-shown */
#define PS_READONLY  0x00040000u

enum { AOP_NONE = 0, AOP_EXISTS, AOP_EQ, AOP_WORD, AOP_DASH, AOP_PREFIX, AOP_SUFFIX, AOP_SUBSTR };
enum { GK_NONE = 0, GK_IS, GK_NOT, GK_HAS };         /* kinds of selector-list pseudo-classes */
enum { PE_NONE = 0, PE_BEFORE, PE_AFTER };            /* generated-content pseudo-elements */

/* One compound selector (tag#id.class[attr]:pseudo). 40 bytes -- the slot size memmap.h reserves.
 *
 * The array holds two kinds of things. Complex selectors (a b > c) live at the BOTTOM, one compound per slot, in order, so
 * "the compound to my left" is just index-1. The arguments of :is()/:where()/:not()/:has() live at the TOP (allocated
 * downwards, see css_comp_top): a compound with PS_GROUP set keeps in `grp` the index of its first GROUP DESCRIPTOR; a
 * descriptor is a slot of its own (alt_kind = GK_*, alt_n members starting at `grp`, `attr_voff` = the next descriptor of
 * the same compound or 0xFFFFFFFF). Chaining descriptors is what lets `a:not(.x):not(.y)` work without a slot per pseudo. */
typedef struct {
    u32 id_hash;
    u32 cls[2];
    u32 grp;
    u32 attr_voff;
    u32 pseudo;
    u16 tag;
    u16 attr_vlen;
    u8 ncls, comb;                       /* comb: the combinator joining this compound to the one on its left (for :has members: its relation to the subject) */
    u8 attr_id, attr_op;
    u8 alt_kind, alt_n;
    signed char nth_a, nth_b;
    u8 attr_icase, pe;                   /* pe: PE_BEFORE / PE_AFTER when the selector ends in ::before / ::after */
    u8 never, pad;                       /* never: :hover, :focus... -- a static page has no pointer to hover with */
} css_comp_t;

typedef struct {
    u32 comp_first, decl_first, spec, order;
    u16 ndecl, next;                     /* next: chain inside its lookup bucket */
    u8 ncomp, key_kind;
    u8 pe;                               /* the rule styles ::before / ::after of the matched element, not the element itself */
    u8 pad[3];
    u32 key;
} css_rule_t;

typedef struct { u16 prop; u8 imp, pad; u32 voff; u32 vlen; } css_decl_t;

#define CSS_BUCKET_N 256
extern u32 css_rule_count;
extern u32 css_comp_count;
extern u32 css_decl_count;
extern u32 css_order;
extern u32 css_comp_top;
extern int css_has_pe;
extern int css_has_counters;
#define CSS_INTERN_MAX 48

extern u32 css_intern_n;
extern int css_overflowed;
extern u16 css_by_tag[TG__COUNT];
extern u16 css_by_cls[CSS_BUCKET_N];
extern u16 css_by_id[CSS_BUCKET_N];
extern u16 css_universal;
#define CSS_NIL 0xFFFF

/* ---------- small string helpers ---------- */
static inline int css_is_ws(u8 c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
static inline u8 css_lc(u8 c) { return (c >= 'A' && c <= 'Z') ? (u8)(c + 32) : c; }
static inline int css_is_digit(u8 c) { return c >= '0' && c <= '9'; }
static inline int css_is_ident(u8 c) { return dom_is_alnum(c) || c == '-' || c == '_' || c >= 0x80; }
/* case-insensitive compare of s[0..n) with a lower-case literal */
static inline int css_kw(const u8 *s, u32 n, const char *lit) {
    u32 i = 0;
    for (; lit[i]; i++) { if (i >= n || css_lc(s[i]) != (u8)lit[i]) return 0; }
    return i == n;
}
static inline u32 css_hash(const u8 *s, u32 n) {               /* FNV-1a, case-sensitive (class and id names are) */
    u32 h = 2166136261u;
    for (u32 i = 0; i < n; i++) { h ^= s[i]; h *= 16777619u; }
    return h ? h : 1;
}
static inline u32 css_hash_lc(const u8 *s, u32 n) {
    u32 h = 2166136261u;
    for (u32 i = 0; i < n; i++) { h ^= css_lc(s[i]); h *= 16777619u; }
    return h ? h : 1;
}

/* ---------- numbers: fixed point x100 ---------- */
/* Parses [+-]digits[.digits] at s[0..n); returns the chars consumed (0 = not a number). */
u32 css_num(const u8 *s, u32 n, int *out100);

/* ---------- custom properties (var(--x)) ----------
 * Two layers. Declarations on :root / html / body / * are collected into the small global table at parse time (they are the
 * overwhelmingly common case and cost nothing per element). Declarations on any OTHER selector are real per-element, inherited
 * custom properties: css_compute() appends them to the scope arena below -- a linked list per element whose tail is the element's
 * `vscope` -- and var() looks the chain up from the element outwards before it falls back to the global table. */
#define CSS_VAR_MAX 48
extern u32 css_var_hash[CSS_VAR_MAX];
extern u32 css_var_off[CSS_VAR_MAX];
extern u32 css_var_len[CSS_VAR_MAX];
extern u32 css_var_count;

#define CSS_SCOPE_MAX 1024
extern u32 css_sc_hash[CSS_SCOPE_MAX];
extern u32 css_sc_off[CSS_SCOPE_MAX];
extern u32 css_sc_len[CSS_SCOPE_MAX];
extern u16 css_sc_parent[CSS_SCOPE_MAX];
extern u32 css_sc_count;
extern u16 css_cur_scope;
#define CSS_SCOPE_UNSET 0xFFFFu
extern u16 css_node_scope[RD_NODE_MAX];

static inline void css_scope_reset(void) { css_sc_count = 1; css_cur_scope = 0; for (u32 i = 0; i < RD_NODE_MAX; i++) css_node_scope[i] = CSS_SCOPE_UNSET; }
static inline u16 css_scope_push(u16 parent, u32 h, u32 off, u32 len) {
    if (css_sc_count >= CSS_SCOPE_MAX) return parent;
    u32 i = css_sc_count++;
    css_sc_hash[i] = h; css_sc_off[i] = off; css_sc_len[i] = len; css_sc_parent[i] = parent;
    return (u16)i;
}

static inline void css_var_set(u32 h, u32 off, u32 len) {
    for (u32 i = 0; i < css_var_count; i++) if (css_var_hash[i] == h) { css_var_off[i] = off; css_var_len[i] = len; return; }
    if (css_var_count < CSS_VAR_MAX) { css_var_hash[css_var_count] = h; css_var_off[css_var_count] = off; css_var_len[css_var_count] = len; css_var_count++; }
}
static inline int css_var_get(u32 h, u32 *off, u32 *len) {
    for (u32 sc = css_cur_scope; sc; sc = css_sc_parent[sc]) if (css_sc_hash[sc] == h) { *off = css_sc_off[sc]; *len = css_sc_len[sc]; return 1; }
    for (u32 i = 0; i < css_var_count; i++) if (css_var_hash[i] == h) { *off = css_var_off[i]; *len = css_var_len[i]; return 1; }
    return 0;
}

/* ---------- colors ---------- */
typedef struct { const char *name; u32 rgb; } css_namedcolor_t;

static inline int css_hexv(u8 c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
/* The colour a translucent colour is composited over. css_apply() points it at the box's backdrop (the colour behind the box), so
 * rgb(255 255 255 / 20%) on a dark page is a light grey rather than the white-on-white it used to be. Default: a white page. */
extern u32 css_blend_base;
static inline u32 css_blend_white(u32 rgb, int a255) {          /* alpha over css_blend_base */
    if (a255 >= 255) return rgb;
    u32 bs = css_blend_base;
    int br = (int)((bs >> 16) & 255), bg = (int)((bs >> 8) & 255), bb = (int)(bs & 255);
    int r = (int)((rgb >> 16) & 255), g = (int)((rgb >> 8) & 255), b = (int)(rgb & 255);
    r = (r * a255 + br * (255 - a255)) / 255; g = (g * a255 + bg * (255 - a255)) / 255; b = (b * a255 + bb * (255 - a255)) / 255;
    return (u32)((r << 16) | (g << 8) | b);
}
static inline int css_clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

static inline int css_hsl_comp(int t, int m1, int m2) {          /* t in 0..360*, m in 0..1000 */
    if (t < 0) t += 360;
    if (t >= 360) t -= 360;
    if (t < 60) return m1 + (m2 - m1) * t / 60;
    if (t < 180) return m2;
    if (t < 240) return m1 + (m2 - m1) * (240 - t) / 60;
    return m1;
}

/* ---- modern colour notations: oklab() oklch() hwb() color() color-mix() light-dark() ----
 * Everything is fixed point (Q12 = 4096 is 1.0); there is no floating point in this kernel. Out-of-gamut results are clamped, not
 * gamut-mapped, and color-mix() mixes in sRGB whatever `in <space>` says -- close enough for the pairs designers actually write. */
extern const u16 css_lin_tab[256];
extern const u16 css_sin_tab[91];
static inline int css_sin12(int deg) {
    deg %= 360; if (deg < 0) deg += 360;
    if (deg <= 90) return css_sin_tab[deg];
    if (deg <= 180) return css_sin_tab[180 - deg];
    if (deg <= 270) return -(int)css_sin_tab[deg - 180];
    return -(int)css_sin_tab[360 - deg];
}
static inline int css_cos12(int deg) { return css_sin12(deg + 90); }
static inline int css_lin_to_srgb(int lin12) {               /* linear light Q12 -> 0..255 */
    if (lin12 <= 0) return 0;
    if (lin12 >= 4096) return 255;
    int t = lin12 << 4, lo = 0, hi = 255;
    while (hi - lo > 1) { int mid = (lo + hi) >> 1; if (css_lin_tab[mid] <= t) lo = mid; else hi = mid; }
    return (t - css_lin_tab[lo] <= css_lin_tab[hi] - t) ? lo : hi;
}
static inline u32 css_oklab_rgb(int L, int a, int b) {       /* all Q12 */
    int l_ = L + ((1623 * a + 884 * b) >> 12), m_ = L - ((432 * a + 262 * b) >> 12), s_ = L - ((367 * a + 5290 * b) >> 12);
    int l = (((l_ * l_) >> 12) * l_) >> 12, m = (((m_ * m_) >> 12) * m_) >> 12, s = (((s_ * s_) >> 12) * s_) >> 12;
    int r = (16698 * l - 13548 * m + 946 * s) >> 12;
    int g = (-5195 * l + 10689 * m - 1398 * s) >> 12;
    int bl = (-17 * l - 2881 * m + 6994 * s) >> 12;
    return (u32)((css_lin_to_srgb(r) << 16) | (css_lin_to_srgb(g) << 8) | css_lin_to_srgb(bl));
}

static inline int css_hue_deg(int v100, int unit) {          /* an angle with its unit -> whole degrees */
    if (unit == 1) return v100 * 360 / 100;
    if (unit == 2) return v100 * 5730 / 10000;
    if (unit == 3) return v100 * 9 / 1000;
    return v100 / 100;
}
static inline int css_alpha255(int v, int pct) { int a = pct ? v * 255 / 10000 : v * 255 / 100; return css_clamp255(a); }

/* Splits the arguments of a function at its top-level commas; returns how many (at most `max`). */
static inline int css_split_commas(const u8 *a, u32 n, u32 *st, u32 *ln, int max) {
    int k = 0, depth = 0; u32 b = 0;
    for (u32 i = 0; i <= n; i++) {
        if (i < n) { if (a[i] == '(') depth++; else if (a[i] == ')') { if (depth) depth--; } }
        if (i == n || (a[i] == ',' && depth == 0)) { if (k < max) { st[k] = b; ln[k] = i - b; k++; } b = i + 1; }
    }
    return k;
}

/* ---------- tokens inside a declaration value ---------- */
int css_tok(const u8 **pp, const u8 *e, const u8 **ts, u32 *tn);

int css_parse_len(const u8 *s, u32 n, css_len_t *out, int fpx, int unitless_ok);

/* ---------- property table ---------- */
#define CSS_PROP_LIST(X) \
 X(DISPLAY,"display") X(COLOR,"color") X(BACKGROUND,"background") X(BACKGROUND_COLOR,"background-color") \
 X(FONT,"font") X(FONT_SIZE,"font-size") X(FONT_WEIGHT,"font-weight") X(FONT_STYLE,"font-style") X(LINE_HEIGHT,"line-height") \
 X(TEXT_ALIGN,"text-align") X(TEXT_DECORATION,"text-decoration") X(TEXT_DECORATION_LINE,"text-decoration-line") \
 X(TEXT_TRANSFORM,"text-transform") X(TEXT_INDENT,"text-indent") X(WHITE_SPACE,"white-space") X(VISIBILITY,"visibility") \
 X(VERTICAL_ALIGN,"vertical-align") \
 X(MARGIN,"margin") X(MARGIN_TOP,"margin-top") X(MARGIN_RIGHT,"margin-right") X(MARGIN_BOTTOM,"margin-bottom") X(MARGIN_LEFT,"margin-left") \
 X(PADDING,"padding") X(PADDING_TOP,"padding-top") X(PADDING_RIGHT,"padding-right") X(PADDING_BOTTOM,"padding-bottom") X(PADDING_LEFT,"padding-left") \
 X(BORDER,"border") X(BORDER_TOP,"border-top") X(BORDER_RIGHT,"border-right") X(BORDER_BOTTOM,"border-bottom") X(BORDER_LEFT,"border-left") \
 X(BORDER_WIDTH,"border-width") X(BORDER_STYLE,"border-style") X(BORDER_COLOR,"border-color") \
 X(BORDER_TOP_WIDTH,"border-top-width") X(BORDER_RIGHT_WIDTH,"border-right-width") X(BORDER_BOTTOM_WIDTH,"border-bottom-width") X(BORDER_LEFT_WIDTH,"border-left-width") \
 X(BORDER_TOP_STYLE,"border-top-style") X(BORDER_RIGHT_STYLE,"border-right-style") X(BORDER_BOTTOM_STYLE,"border-bottom-style") X(BORDER_LEFT_STYLE,"border-left-style") \
 X(BORDER_TOP_COLOR,"border-top-color") X(BORDER_RIGHT_COLOR,"border-right-color") X(BORDER_BOTTOM_COLOR,"border-bottom-color") X(BORDER_LEFT_COLOR,"border-left-color") \
 X(WIDTH,"width") X(HEIGHT,"height") X(MIN_WIDTH,"min-width") X(MAX_WIDTH,"max-width") X(MIN_HEIGHT,"min-height") X(MAX_HEIGHT,"max-height") \
 X(FLOAT,"float") X(CLEAR,"clear") X(POSITION,"position") X(OVERFLOW,"overflow") X(OVERFLOW_X,"overflow-x") X(OVERFLOW_Y,"overflow-y") \
 X(BOX_SIZING,"box-sizing") X(OPACITY,"opacity") X(LIST_STYLE,"list-style") X(LIST_STYLE_TYPE,"list-style-type") \
 X(BORDER_COLLAPSE,"border-collapse") X(BORDER_SPACING,"border-spacing") \
 X(FLEX,"flex") X(FLEX_DIRECTION,"flex-direction") X(FLEX_WRAP,"flex-wrap") X(FLEX_FLOW,"flex-flow") X(FLEX_GROW,"flex-grow") \
 X(FLEX_SHRINK,"flex-shrink") X(FLEX_BASIS,"flex-basis") X(JUSTIFY_CONTENT,"justify-content") X(ALIGN_ITEMS,"align-items") \
 X(ALIGN_SELF,"align-self") X(GAP,"gap") X(ROW_GAP,"row-gap") X(COLUMN_GAP,"column-gap") X(GRID_GAP,"grid-gap") X(ORDER,"order") \
 X(GRID_TEMPLATE_COLUMNS,"grid-template-columns") X(TOP,"top") X(LEFT,"left") X(RIGHT,"right") X(BOTTOM,"bottom") \
 X(CLIP,"clip") X(CLIP_PATH,"clip-path") \
 X(BORDER_RADIUS,"border-radius") X(BOX_SHADOW,"box-shadow") X(INSET,"inset") \
 X(CONTENT,"content") X(COUNTER_RESET,"counter-reset") X(COUNTER_INCREMENT,"counter-increment") X(Z_INDEX,"z-index") \
 X(TEXT_OVERFLOW,"text-overflow") X(ASPECT_RATIO,"aspect-ratio") X(TRANSFORM,"transform") \
 X(MARGIN_INLINE,"margin-inline") X(MARGIN_BLOCK,"margin-block") X(MARGIN_INLINE_START,"margin-inline-start") X(MARGIN_INLINE_END,"margin-inline-end") \
 X(MARGIN_BLOCK_START,"margin-block-start") X(MARGIN_BLOCK_END,"margin-block-end") \
 X(PADDING_INLINE,"padding-inline") X(PADDING_BLOCK,"padding-block") X(PADDING_INLINE_START,"padding-inline-start") X(PADDING_INLINE_END,"padding-inline-end") \
 X(PADDING_BLOCK_START,"padding-block-start") X(PADDING_BLOCK_END,"padding-block-end") \
 X(INSET_INLINE,"inset-inline") X(INSET_BLOCK,"inset-block") X(INSET_INLINE_START,"inset-inline-start") X(INSET_INLINE_END,"inset-inline-end") \
 X(INSET_BLOCK_START,"inset-block-start") X(INSET_BLOCK_END,"inset-block-end") \
 X(INLINE_SIZE,"inline-size") X(BLOCK_SIZE,"block-size") X(MIN_INLINE_SIZE,"min-inline-size") X(MAX_INLINE_SIZE,"max-inline-size") \
 X(MIN_BLOCK_SIZE,"min-block-size") X(MAX_BLOCK_SIZE,"max-block-size") \
 X(BORDER_TOP_LEFT_RADIUS,"border-top-left-radius") X(BORDER_TOP_RIGHT_RADIUS,"border-top-right-radius") \
 X(BORDER_BOTTOM_LEFT_RADIUS,"border-bottom-left-radius") X(BORDER_BOTTOM_RIGHT_RADIUS,"border-bottom-right-radius")

enum {
    CP_NONE = 0,
#define X(id, nm) CP_##id,
    CSS_PROP_LIST(X)
#undef X
    CP__COUNT
};
#define CSS_CUSTOM_PROP 0xFFF0u         /* css_decl_t.prop of a per-element custom property (--name) -- never a real property id */
extern const char *const css_prop_names[CP__COUNT];
static inline u32 css_prop_id(const u8 *s, u32 n) {
    if (n < 3 || n > 28) return CP_NONE;
    for (u32 i = 1; i < CP__COUNT; i++) {
        const char *nm = css_prop_names[i];
        u32 k = 0;
        while (k < n && nm[k] && css_lc(s[k]) == (u8)nm[k]) k++;
        if (k == n && nm[k] == 0) return i;
    }
    return CP_NONE;
}

/* ============================================================
 * selectors
 * ============================================================ */
static inline void css_reset(void) {
    css_rule_count = css_comp_count = css_decl_count = css_order = 0;
    css_comp_top = RD_CSS_COMP_MAX; css_has_pe = css_has_counters = 0;
    css_overflowed = 0;
    css_var_count = 0; css_intern_n = 0;
    css_scope_reset();
    for (u32 i = 0; i < TG__COUNT; i++) css_by_tag[i] = CSS_NIL;
    for (u32 i = 0; i < CSS_BUCKET_N; i++) { css_by_cls[i] = CSS_NIL; css_by_id[i] = CSS_NIL; }
    css_universal = CSS_NIL;
}

static inline u32 css_ident_end(const u8 *s, u32 i, u32 n) { while (i < n && css_is_ident(s[i])) i++; return i; }

typedef struct { u32 ids, cls, tags; } css_spec_t;
static inline u32 css_spec_val(const css_spec_t *p) { return (p->ids > 255 ? 255u : p->ids) << 16 | (p->cls > 255 ? 255u : p->cls) << 8 | (p->tags > 255 ? 255u : p->tags); }

/* pseudo-classes that need a pointer, a focus, a history or a fullscreen to be true: on a static page they are never true */
static inline int css_pseudo_never(const u8 *nm, u32 ln) {
    static const char *const names[] = { "hover", "focus", "active", "visited", "focus-within", "focus-visible", "target", "target-within", "fullscreen",
        "modal", "popover-open", "picture-in-picture", "indeterminate", "invalid", "user-invalid", "user-valid", "autofill", "-webkit-autofill", "default",
        "current", "past", "future", "playing", "paused", "local-link", "out-of-range", "-moz-focusring", "open-in-new" };
    for (u32 i = 0; i < sizeof(names) / sizeof(names[0]); i++) if (css_kw(nm, ln, names[i])) return 1;
    return 0;
}

static inline void css_bucket_add(u32 ri) {
    css_rule_t *r = &RD_CSS_RULES[ri];
    css_comp_t *last = &RD_CSS_COMPS[r->comp_first + r->ncomp - 1];
    u16 *head;
    if (last->id_hash) { r->key_kind = 3; r->key = last->id_hash; head = &css_by_id[last->id_hash & (CSS_BUCKET_N - 1)]; }
    else if (last->ncls) { r->key_kind = 2; r->key = last->cls[0]; head = &css_by_cls[last->cls[0] & (CSS_BUCKET_N - 1)]; }
    else if (last->tag) { r->key_kind = 1; r->key = last->tag; head = &css_by_tag[last->tag]; }
    else { r->key_kind = 0; r->key = 0; head = &css_universal; }
    r->next = *head; *head = (u16)ri;
}

/* ============================================================
 * declarations & sheets
 * ============================================================ */
/* Walks `name: value [!important];` items in base[*pi..end). Returns 0 when there are no more. */
int css_next_decl(const u8 *base, u32 *pi, u32 end, u32 *ns, u32 *nn, u32 *vs, u32 *vn, int *imp);

static inline int css_is_rootish(u32 first, int ncomp) {
    if (ncomp != 1) return 0;
    css_comp_t *c = &RD_CSS_COMPS[first];
    if (c->pseudo & PS_ROOT) return 1;
    if (c->tag == TG_HTML || c->tag == TG_BODY) return !c->ncls && !c->id_hash;
    return c->tag == 0 && !c->ncls && !c->id_hash && !c->pseudo && !c->attr_id;
}

/* ============================================================
 * matching
 * ============================================================ */
static inline u32 css_parent_elem(u32 node) {
    u32 p = RD_NODES[node].parent;
    return (p && RD_NODES[p].kind == RDK_ELEM) ? p : 0;
}
static inline u32 css_prev_elem(u32 node) {
    u32 p = RD_NODES[node].parent, prev = 0;
    if (!p) return 0;
    for (u32 c = RD_NODES[p].first; c && c != node; c = RD_NODES[c].next) if (RD_NODES[c].kind == RDK_ELEM) prev = c;
    return prev;
}
static inline int css_has_class(u32 node, u32 h) {
    u32 len; const u8 *v = dom_attr(node, AT_CLASS, &len);
    if (!v) return 0;
    for (u32 i = 0; i < len; ) {
        while (i < len && css_is_ws(v[i])) i++;
        u32 st = i; while (i < len && !css_is_ws(v[i])) i++;
        if (i > st && css_hash(v + st, i - st) == h) return 1;
    }
    return 0;
}

static inline int css_is_form_control(u32 tag) { return tag == TG_INPUT || tag == TG_BUTTON || tag == TG_SELECT || tag == TG_TEXTAREA || tag == TG_OPTION || tag == TG_OPTGROUP || tag == TG_FIELDSET; }

int css_match_from(u32 node, const css_comp_t *comps, int idx);

/* ============================================================
 * computed style: initial values, inheritance, applying declarations
 * ============================================================ */
static inline void css_zero(void *p, u32 n) { u8 *b = (u8 *)p; for (u32 i = 0; i < n; i++) b[i] = 0; }

void css_style_init(css_style_t *s);
static inline void css_style_inherit(css_style_t *s, const css_style_t *par) {
    css_style_init(s);
    if (!par) return;
    s->color = par->color; s->fpx = par->fpx; s->cell = par->cell; s->flags = par->flags;
    s->text_align = par->text_align; s->white_space = par->white_space; s->visibility = par->visibility;
    s->text_transform = par->text_transform; s->list_style = par->list_style; s->lh = par->lh; s->lh_mode = par->lh_mode;
    s->border_collapse = par->border_collapse; s->spacing_x = par->spacing_x; s->spacing_y = par->spacing_y;
    s->text_indent = par->text_indent; s->hidden_text = par->hidden_text;
    s->backdrop = par->backdrop; s->vscope = par->vscope;
}

static inline int css_cell_for(int fpx) {
    int c = (fpx * CSS_ZOOM_NUM + CSS_ZOOM_DEN / 2) / CSS_ZOOM_DEN;
    return c < CSS_MIN_CELL ? CSS_MIN_CELL : c > CSS_MAX_CELL ? CSS_MAX_CELL : c;
}
static inline void css_set_fpx(css_style_t *s, int fpx) {
    if (fpx < 1) fpx = 1;
    if (fpx > 400) fpx = 400;
    s->fpx = (short)fpx; s->cell = (u8)css_cell_for(fpx);
}

static inline int css_border_width_tok(const u8 *v, u32 n, int fpx) {
    if (css_kw(v, n, "thin")) return 1;
    if (css_kw(v, n, "medium")) return 2;
    if (css_kw(v, n, "thick")) return 3;
    css_len_t l;
    if (!css_parse_len(v, n, &l, fpx, 0) || l.pct) return -1;
    return l.px < 0 ? 0 : l.px > 40 ? 40 : l.px;
}
static inline void css_set_color(u32 *dst, u32 c, u32 cur) { *dst = (c == CSS_CURRENT) ? cur : c; }

int css_list_style_kw(const u8 *v, u32 n);

static inline int css_flex_align_kw(const u8 *v, u32 n, int allow_auto) {
    if (css_kw(v, n, "stretch") || css_kw(v, n, "normal")) return AI_STRETCH;
    if (css_kw(v, n, "flex-start") || css_kw(v, n, "start") || css_kw(v, n, "baseline") || css_kw(v, n, "self-start")) return AI_START;
    if (css_kw(v, n, "flex-end") || css_kw(v, n, "end") || css_kw(v, n, "self-end")) return AI_END;
    if (css_kw(v, n, "center")) return AI_CENTER;
    if (allow_auto && css_kw(v, n, "auto")) return AI_AUTO;
    return -1;
}

static inline u32 css_mix(u32 c, u32 back, int a255) {          /* colour c at opacity a255 over colour `back` */
    if (a255 >= 255) return c;
    int r = (int)((c >> 16) & 255), g = (int)((c >> 8) & 255), b = (int)(c & 255);
    int br = (int)((back >> 16) & 255), bg = (int)((back >> 8) & 255), bb = (int)(back & 255);
    r = (r * a255 + br * (255 - a255)) / 255; g = (g * a255 + bg * (255 - a255)) / 255; b = (b * a255 + bb * (255 - a255)) / 255;
    return (u32)((r << 16) | (g << 8) | b);
}
static inline int css_has_word(const u8 *v, u32 n, const char *w) {
    u32 wl = 0; while (w[wl]) wl++;
    for (u32 i = 0; i + wl <= n; i++) { u32 k = 0; while (k < wl && css_lc(v[i + k]) == (u8)w[k]) k++; if (k == wl) return 1; }
    return 0;
}

void css_apply(css_style_t *s, u32 prop, const u8 *v, u32 n, const css_style_t *par);

/* ============================================================
 * presentational attributes (HTML4 leftovers that millions of pages still use)
 * ============================================================ */
/* "120", "120px", "50%" -> css_len_t */
static inline int css_attr_len(const u8 *v, u32 n, css_len_t *out) {
    int x; u32 c = css_num(v, n, &x);
    if (!c || x < 0) return 0;
    if (c < n && v[c] == '%') { out->px = 0; out->pct = (short)(x / 10 > 30000 ? 30000 : x / 10); return 1; }
    int px = (x * CSS_ZOOM_NUM + (CSS_ZOOM_DEN * 100) / 2) / (CSS_ZOOM_DEN * 100);
    if (x > 0 && px < 1) px = 1;
    *out = css_len_px(px); return 1;
}
static inline int css_zoom_px(int css_px) { int p = (css_px * CSS_ZOOM_NUM + CSS_ZOOM_DEN / 2) / CSS_ZOOM_DEN; return (css_px > 0 && p < 1) ? 1 : p; }

/* ============================================================
 * the cascade
 * ============================================================ */
static inline void css_apply_inline(u32 node, css_style_t *s, const css_style_t *par, int want_important) {
    u32 len; const u8 *v = dom_attr(node, AT_STYLE, &len);
    if (!v) return;
    u32 p = (u32)(v - RD_POOL), end = p + len, ns, nn, vs, vn; int imp;
    while (css_next_decl(RD_POOL, &p, end, &ns, &nn, &vs, &vn, &imp)) {
        if (imp != want_important) continue;
        u32 pid = css_prop_id(RD_POOL + ns, nn);
        if (pid != CP_NONE) css_apply(s, pid, RD_POOL + vs, vn, par);
    }
}

#define CSS_MAX_MATCH 192
static inline void css_collect(u16 head, u32 node, u16 *m, int *nm, u8 pe) {
    for (u16 r = head; r != CSS_NIL; r = RD_CSS_RULES[r].next) {
        css_rule_t *rule = &RD_CSS_RULES[r];
        if (rule->pe != pe) continue;                                /* ::before / ::after rules style the generated boxes, not the element */
        if (*nm >= CSS_MAX_MATCH) { css_overflowed = 1; return; }
        if (css_match_from(node, &RD_CSS_COMPS[rule->comp_first], (int)rule->ncomp - 1)) m[(*nm)++] = r;
    }
}

/* Nodes the layout engine makes up for ::before / ::after carry one of these in rd_node_t.flags. They are real element nodes
 * (so every layout path can treat them like any child) that are NOT linked into their owner's child chain: selectors, the
 * JavaScript DOM and :empty never see them. Their parent link points at the owner. */
#define DOMF_PE_BEFORE 0x0002
#define DOMF_PE_AFTER  0x0004
#define DOMF_PE_MASK   0x0006

/* Computes the style of element `node` given its parent's computed style (NULL for the root).
 * For a made-up ::before / ::after node, `par` is the OWNER's style and the rules are the ones whose selector ends in that pseudo-element. */
void css_compute(u32 node, const css_style_t *par, css_style_t *s);

/* Sets up the engine's stylesheets for the document just parsed: UA sheet, then every <style> in order. */
void css_load_document(void);

#endif
