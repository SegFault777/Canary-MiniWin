/* SPDX-License-Identifier: GPL-3.0-only */
/* dom.c -- the definitions of web/dom.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "web/dom.h"
#include "arch/i386/mm/memmap.h"
#include "kernel/types.h"
#include "web/layout.h"

const char *const rd_tag_names[TG__COUNT] = {
    0, "?",
#define X(id, nm) nm,
    RD_TAG_LIST(X)
#undef X
};

const char *const rd_attr_names[AT__COUNT] = {
    0,
#define X(id, nm) nm,
    RD_ATTR_LIST(X)
#undef X
};

/* ---- the document ---- */
u32 dom_node_count;      /* includes node 0 */

u32 dom_attr_count;

u32 dom_pool_len;

int dom_truncated;

u32 dom_html;

u32 dom_head;

u32 dom_body;

u32 dom_stk[DOM_STACK_MAX];

u32 dom_sp;

int dom_in_head;

u32 dom_txt_node;        /* text node currently being extended (0 = start a new one on the next byte) */

int dom_skip_lf;         /* swallow one leading newline (right after <pre>/<textarea>/<listing>) */

int dom_foreign;         /* inside <svg>/<math>: "/>" really does self-close there */

/* "special" elements in the spec's sense: the ones an unmatched end tag must not reach across */
static inline int dom_tag_is_special(u32 t) {
    switch (t) {
        case TG_ADDRESS: case TG_ARTICLE: case TG_ASIDE: case TG_BLOCKQUOTE: case TG_BODY: case TG_BR: case TG_BUTTON:
        case TG_CAPTION: case TG_CENTER: case TG_COL: case TG_COLGROUP: case TG_DD: case TG_DETAILS: case TG_DIR: case TG_DIV:
        case TG_DL: case TG_DT: case TG_EMBED: case TG_FIELDSET: case TG_FIGCAPTION: case TG_FIGURE: case TG_FOOTER:
        case TG_FORM: case TG_H1: case TG_H2: case TG_H3: case TG_H4: case TG_H5: case TG_H6: case TG_HEAD: case TG_HEADER:
        case TG_HGROUP: case TG_HR: case TG_HTML: case TG_IFRAME: case TG_IMG: case TG_INPUT: case TG_LI: case TG_LINK:
        case TG_LISTING: case TG_MAIN: case TG_MARQUEE: case TG_MENU: case TG_META: case TG_NAV: case TG_NOEMBED:
        case TG_NOFRAMES: case TG_NOSCRIPT: case TG_OBJECT: case TG_OL: case TG_P: case TG_PARAM: case TG_PLAINTEXT:
        case TG_PRE: case TG_SCRIPT: case TG_SEARCH: case TG_SECTION: case TG_SELECT: case TG_SOURCE: case TG_STYLE:
        case TG_SUMMARY: case TG_TABLE: case TG_TBODY: case TG_TD: case TG_TEMPLATE: case TG_TEXTAREA: case TG_TFOOT:
        case TG_TH: case TG_THEAD: case TG_TITLE: case TG_TR: case TG_TRACK: case TG_UL: case TG_WBR: case TG_XMP:
            return 1;
        default: return 0;
    }
}

/* opening one of these closes a <p> that is still open */
static inline int dom_tag_closes_p(u32 t) {
    switch (t) {
        case TG_ADDRESS: case TG_ARTICLE: case TG_ASIDE: case TG_BLOCKQUOTE: case TG_CENTER: case TG_DETAILS:
        case TG_DIALOG: case TG_DIR: case TG_DIV: case TG_DL: case TG_FIELDSET: case TG_FIGCAPTION: case TG_FIGURE:
        case TG_FOOTER: case TG_FORM: case TG_H1: case TG_H2: case TG_H3: case TG_H4: case TG_H5: case TG_H6:
        case TG_HEADER: case TG_HGROUP: case TG_HR: case TG_LI: case TG_DD: case TG_DT: case TG_LISTING: case TG_MAIN:
        case TG_MENU: case TG_NAV: case TG_OL: case TG_P: case TG_PLAINTEXT: case TG_PRE: case TG_SEARCH:
        case TG_SECTION: case TG_SUMMARY: case TG_TABLE: case TG_UL: case TG_XMP:
            return 1;
        default: return 0;
    }
}

/* Maps one Unicode code point to the bytes stored in the pool; returns the count (0..4). */
u32 dom_map_cp(u32 cp, u8 *out) {
    static const char latin1[] =   /* U+00C0..U+00FF reduced to the nearest ASCII letter */
        "AAAAAAACEEEEIIIIDNOOOOO*OUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    const char *s = 0;
    if (cp < 0x80) { out[0] = (u8)cp; return 1; }
    if (cp == 0xA0) { out[0] = 0x01; return 1; }
    if (dom_is_hangul(cp)) {
        out[0] = (u8)(0xE0 | (cp >> 12)); out[1] = (u8)(0x80 | ((cp >> 6) & 0x3F)); out[2] = (u8)(0x80 | (cp & 0x3F));
        return 3;
    }
    if (cp == 0xD7) { out[0] = 'x'; return 1; }
    if (cp >= 0xC0 && cp <= 0xFF) { out[0] = (u8)latin1[cp - 0xC0]; return 1; }
    switch (cp) {
        case 0x2013: case 0x2014: case 0x2212: case 0x2010: case 0x2011: case 0x2012: s = "-"; break;
        case 0x2018: case 0x2019: case 0x2032: case 0x201A: case 0x2039: case 0x203A: s = "'"; break;
        case 0x201C: case 0x201D: case 0x2033: case 0x201E: s = "\""; break;
        case 0x2022: case 0x25CF: case 0x25AA: case 0x25E6: case 0x2605: case 0x2606: case 0x2043: s = "*"; break;
        case 0x2026: s = "..."; break;
        case 0xB7: case 0x2027: case 0x22C5: s = "."; break;
        case 0xA9: s = "(c)"; break;      case 0xAE: s = "(R)"; break;      case 0x2122: s = "TM"; break;
        case 0xAB: s = "<<"; break;       case 0xBB: s = ">>"; break;
        case 0x2190: s = "<-"; break;     case 0x2192: s = "->"; break;     case 0x2191: s = "^"; break;
        case 0x2193: s = "v"; break;      case 0x2194: s = "<->"; break;
        case 0x25B6: case 0x25BA: s = ">"; break;
        case 0x25C0: case 0x25C4: s = "<"; break;
        case 0x25B2: case 0x2303: s = "^"; break;
        case 0x25BC: case 0x25BE: case 0x2304: s = "v"; break;
        case 0x2713: case 0x2714: s = "v"; break;      case 0x2715: case 0x2717: case 0x2718: s = "x"; break;
        case 0x2665: case 0x2764: s = "<3"; break;
        case 0xB0: s = "o"; break;        case 0xB1: s = "+/-"; break;
        case 0xA3: s = "L"; break;        case 0xA5: s = "Y"; break;        case 0x20AC: s = "E"; break;
        case 0xA2: s = "c"; break;        case 0xA7: s = "S"; break;        case 0xB6: s = "P"; break;
        case 0xBD: s = "1/2"; break;      case 0xBC: s = "1/4"; break;      case 0xBE: s = "3/4"; break;
        case 0xB2: s = "2"; break;        case 0xB3: s = "3"; break;        case 0xB9: s = "1"; break;
        case 0xB5: s = "u"; break;        case 0xA1: s = "!"; break;        case 0xBF: s = "?"; break;
        case 0x2009: case 0x2002: case 0x2003: case 0x2005: case 0x2006: case 0x202F: s = " "; break;
        case 0xAD: case 0x200B: case 0x200C: case 0x200D: case 0xFEFF: case 0x200E: case 0x200F: return 0;
        default: s = "?"; break;
    }
    u32 n = 0;
    while (s[n] && n < 4) { out[n] = (u8)s[n]; n++; }
    return n;
}

static const dom_ent_t dom_ents[] = {
    {"amp",'&'},{"lt",'<'},{"gt",'>'},{"quot",'"'},{"apos",'\''},{"nbsp",0xA0},{"copy",0xA9},{"reg",0xAE},
    {"trade",0x2122},{"laquo",0xAB},{"raquo",0xBB},{"middot",0xB7},{"hellip",0x2026},{"mdash",0x2014},{"ndash",0x2013},
    {"lsquo",0x2018},{"rsquo",0x2019},{"ldquo",0x201C},{"rdquo",0x201D},{"sbquo",0x201A},{"bdquo",0x201E},{"bull",0x2022},
    {"times",0xD7},{"divide",0xF7},{"deg",0xB0},{"plusmn",0xB1},{"larr",0x2190},{"rarr",0x2192},{"uarr",0x2191},
    {"darr",0x2193},{"harr",0x2194},{"shy",0xAD},{"zwnj",0x200C},{"zwj",0x200D},{"ensp",0x2002},{"emsp",0x2003},
    {"thinsp",0x2009},{"euro",0x20AC},{"pound",0xA3},{"yen",0xA5},{"cent",0xA2},{"sect",0xA7},{"para",0xB6},
    {"frac12",0xBD},{"frac14",0xBC},{"frac34",0xBE},{"sup2",0xB2},{"sup3",0xB3},{"sup1",0xB9},{"micro",0xB5},
    {"iexcl",0xA1},{"iquest",0xBF},{"hearts",0x2665},{"check",0x2713},{"star",0x2606},{"starf",0x2605},
    {"lsaquo",0x2039},{"rsaquo",0x203A},{"prime",0x2032},{"Prime",0x2033},{"minus",0x2212},{"infin",0x221E},
    {"ne",0x2260},{"le",0x2264},{"ge",0x2265},{"asymp",0x2248},{"permil",0x2030},{"dagger",0x2020},{"Dagger",0x2021},
    {"agrave",0xE0},{"aacute",0xE1},{"acirc",0xE2},{"atilde",0xE3},{"auml",0xE4},{"aring",0xE5},{"ccedil",0xE7},
    {"egrave",0xE8},{"eacute",0xE9},{"ecirc",0xEA},{"euml",0xEB},{"igrave",0xEC},{"iacute",0xED},{"icirc",0xEE},
    {"iuml",0xEF},{"ntilde",0xF1},{"ograve",0xF2},{"oacute",0xF3},{"ocirc",0xF4},{"otilde",0xF5},{"ouml",0xF6},
    {"ugrave",0xF9},{"uacute",0xFA},{"ucirc",0xFB},{"uuml",0xFC},{"yacute",0xFD},{"szlig",0xDF},
    {"Agrave",0xC0},{"Aacute",0xC1},{"Acirc",0xC2},{"Atilde",0xC3},{"Auml",0xC4},{"Aring",0xC5},{"Ccedil",0xC7},
    {"Egrave",0xC8},{"Eacute",0xC9},{"Ecirc",0xCA},{"Euml",0xCB},{"Iacute",0xCD},{"Ntilde",0xD1},{"Oacute",0xD3},
    {"Ouml",0xD6},{"Uacute",0xDA},{"Uuml",0xDC},
};

/* Decodes a character reference starting just AFTER the '&' at s[0..avail). Returns the bytes consumed
 * (including the ';' when there is one), or 0 if this '&' is just an ampersand. `in_attr` is the spec's
 * attribute-value rule: a legacy no-semicolon reference followed by '=' or a letter is left alone. */
static inline u32 dom_entity(const u8 *s, u32 avail, u32 *cp_out, int in_attr) {
    if (avail == 0) return 0;
    if (s[0] == '#') {
        u32 i = 1, v = 0; int hex = 0, nd = 0;
        if (i < avail && (s[i] == 'x' || s[i] == 'X')) { hex = 1; i++; }
        while (i < avail && nd < 8) {
            u8 c = s[i]; u32 d;
            if (c >= '0' && c <= '9') d = (u32)(c - '0');
            else if (hex && c >= 'a' && c <= 'f') d = (u32)(c - 'a' + 10);
            else if (hex && c >= 'A' && c <= 'F') d = (u32)(c - 'A' + 10);
            else break;
            v = v * (hex ? 16u : 10u) + d; i++; nd++;
        }
        if (nd == 0) return 0;
        if (i < avail && s[i] == ';') i++;
        if (v == 0 || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) v = 0xFFFD;
        *cp_out = v; return i;
    }
    u32 n = 0;
    while (n < avail && n < 10 && dom_is_alnum(s[n])) n++;
    if (n == 0) return 0;
    int semi = (n < avail && s[n] == ';');
    for (u32 k = 0; k < sizeof(dom_ents) / sizeof(dom_ents[0]); k++) {
        if (dom_name_eq(s, n, dom_ents[k].name)) {
            if (!semi) {
                /* legacy references that may omit the semicolon */
                int legacy = dom_ents[k].cp == '&' || dom_ents[k].cp == '<' || dom_ents[k].cp == '>' || dom_ents[k].cp == '"' ||
                             dom_ents[k].cp == 0xA0 || dom_ents[k].cp == 0xA9 || dom_ents[k].cp == 0xAE;
                if (!legacy) return 0;
                if (in_attr && n < avail && (s[n] == '=')) return 0;
            }
            *cp_out = dom_ents[k].cp; return n + (semi ? 1 : 0);
        }
    }
    return 0;
}

/* Decodes one UTF-8 sequence at p[0..avail); returns bytes consumed (>= 1). Bad bytes become U+FFFD one at a time. */
static inline u32 dom_utf8(const u8 *p, u32 avail, u32 *cp) {
    u8 c = p[0];
    if (c < 0x80) { *cp = c; return 1; }
    u32 need = (c >= 0xF0 && c < 0xF8) ? 4 : (c >= 0xE0 && c < 0xF0) ? 3 : (c >= 0xC2 && c < 0xE0) ? 2 : 0;
    if (need == 0 || need > avail) { *cp = 0xFFFD; return 1; }
    u32 v = need == 2 ? (u32)(c & 0x1F) : need == 3 ? (u32)(c & 0x0F) : (u32)(c & 0x07);
    for (u32 i = 1; i < need; i++) {
        if ((p[i] & 0xC0) != 0x80) { *cp = 0xFFFD; return 1; }
        v = (v << 6) | (u32)(p[i] & 0x3F);
    }
    *cp = v; return need;
}

/* The text sink: bytes go to the end of the pool and onto the current text node, which is created on the
 * first byte and is extended in place for as long as nothing else has been written to the pool in between. */
static inline void dom_text_byte(u8 c) {
    if (dom_pool_len + 8 >= RD_POOL_SIZE) { dom_truncated = 1; return; }
    if (dom_txt_node == 0) {
        u32 par = dom_cur();
        u32 last = RD_NODES[par].last;
        if (last && RD_NODES[last].kind == RDK_TEXT && RD_NODES[last].a + RD_NODES[last].b == dom_pool_len) {
            dom_txt_node = last;
        } else {
            u32 n = dom_new_node(RDK_TEXT, 0);
            if (!n) return;
            RD_NODES[n].a = dom_pool_len;
            dom_append(par, n);
            dom_txt_node = n;
        }
    }
    RD_POOL[dom_pool_len++] = c;
    RD_NODES[dom_txt_node].b++;
}

/* Appends h[0..n) as text to the current element. `decode` = resolve character references. */
void dom_add_text(const u8 *h, u32 n, int decode) {
    u32 i = 0;
    if (dom_in_head && dom_cur_tag() == TG_HEAD) {      /* whitespace between head elements is nobody's business */
        int any = 0;
        for (u32 k = 0; k < n; k++) if (!dom_is_ws(h[k])) { any = 1; break; }
        if (!any) return;
        dom_enter_body();
    }
    if (dom_skip_lf) {
        dom_skip_lf = 0;
        if (n > 0 && h[0] == '\n') i = 1;
        else if (n > 1 && h[0] == '\r' && h[1] == '\n') i = 2;
    }
    int pre = dom_in_pre();
    while (i < n && !dom_truncated) {
        u32 cp, used;
        u8 c = h[i];
        if (c == '&' && decode) {
            u32 e = dom_entity(h + i + 1, n - i - 1, &cp, 0);
            if (e) { i += 1 + e; goto emit; }
        }
        if (c == '\r') { i++; if (i < n && h[i] == '\n') i++; cp = '\n'; goto emit; }
        used = dom_utf8(h + i, n - i, &cp);
        i += used;
    emit:
        if (cp == '\t' && pre) { for (int k = 0; k < 4; k++) dom_text_byte(' '); continue; }
        if (cp == '\f' || cp == '\t' || cp == '\n') { dom_text_byte(cp == '\f' ? ' ' : (u8)cp); continue; }
        if (cp < 0x20 || cp == 0x7F) continue;
        u8 out[4];
        u32 k = dom_map_cp(cp, out);
        for (u32 j = 0; j < k; j++) dom_text_byte(out[j]);
    }
}

/* `afirst/acount`: this tag's attributes, already sitting at the end of RD_ATTRS; `pool_mark`: where the pool
 * stood before the first of their values was written (so a dropped tag can give both back). */
static inline u32 dom_start(u32 tag, u32 afirst, u32 acount, u32 pool_mark, int selfclose) {
    dom_txt_node = 0;
    if (tag == TG_HTML) {
        if (RD_NODES[dom_html].b == 0 && acount && afirst + acount == dom_attr_count) { RD_NODES[dom_html].a = afirst; RD_NODES[dom_html].b = acount; }
        else { dom_attr_count = afirst; dom_pool_len = pool_mark; }
        return 0;
    }
    if (tag == TG_HEAD) { dom_attr_count = afirst; dom_pool_len = pool_mark; return 0; }
    if (tag == TG_BODY) {
        dom_enter_body();
        if (RD_NODES[dom_body].b == 0 && acount && afirst + acount == dom_attr_count) { RD_NODES[dom_body].a = afirst; RD_NODES[dom_body].b = acount; }
        else { dom_attr_count = afirst; dom_pool_len = pool_mark; }
        return 0;
    }
    if (tag == TG_FRAME || tag == TG_FRAMESET) { dom_attr_count = afirst; dom_pool_len = pool_mark; return 0; }
    if (dom_in_head && !dom_tag_is_headish(tag)) dom_enter_body();

    if (!dom_in_head) {
        if (dom_tag_closes_p(tag)) dom_close_p();
        if (dom_tag_is_heading(tag) && dom_tag_is_heading(dom_cur_tag())) dom_sp--;
        switch (tag) {
            case TG_LI:
                for (int i = (int)dom_sp - 1; i >= 0; i--) {
                    u32 t = RD_NODES[dom_stk[i]].tag;
                    if (t == TG_LI) { dom_pop_to(i); break; }
                    if (dom_tag_is_special(t) && t != TG_ADDRESS && t != TG_DIV && t != TG_P) break;
                }
                break;
            case TG_DD: case TG_DT:
                for (int i = (int)dom_sp - 1; i >= 0; i--) {
                    u32 t = RD_NODES[dom_stk[i]].tag;
                    if (t == TG_DD || t == TG_DT) { dom_pop_to(i); break; }
                    if (dom_tag_is_special(t) && t != TG_ADDRESS && t != TG_DIV && t != TG_P) break;
                }
                break;
            case TG_OPTION: if (dom_cur_tag() == TG_OPTION) dom_sp--; break;
            case TG_OPTGROUP: if (dom_cur_tag() == TG_OPTION) dom_sp--; if (dom_cur_tag() == TG_OPTGROUP) dom_sp--; break;
            case TG_A: { int i = dom_find(TG_A, SCOPE_GENERIC); if (i >= 0) dom_pop_to(i); } break;
            case TG_BUTTON: { int i = dom_find(TG_BUTTON, SCOPE_GENERIC); if (i >= 0) dom_pop_to(i); } break;
            case TG_CAPTION: case TG_COLGROUP: case TG_THEAD: case TG_TBODY: case TG_TFOOT:
                while (dom_sp > 2 && dom_cur_tag() != TG_TABLE && dom_cur_tag() != TG_TEMPLATE) dom_sp--;
                break;
            case TG_TR:
                while (dom_sp > 2) {
                    u32 t = dom_cur_tag();
                    if (t == TG_TABLE || t == TG_TBODY || t == TG_THEAD || t == TG_TFOOT || t == TG_TEMPLATE) break;
                    dom_sp--;
                }
                break;
            case TG_TD: case TG_TH: {
                while (dom_sp > 2) {
                    u32 t = dom_cur_tag();
                    if (t == TG_TR || t == TG_TABLE || t == TG_TBODY || t == TG_THEAD || t == TG_TFOOT || t == TG_TEMPLATE) break;
                    dom_sp--;
                }
                u32 t = dom_cur_tag();
                if (t == TG_TABLE || t == TG_TBODY || t == TG_THEAD || t == TG_TFOOT) dom_insert_elem(TG_TR, 0, 0, 1);   /* a <td> with no <tr>: supply one */
            } break;
            default: break;
        }
    }

    int is_void = dom_tag_is_void(tag);
    int foreign_root = (tag == TG_SVG || tag == TG_MATH);
    u32 n = dom_insert_elem(tag, afirst, acount, !(is_void || (selfclose && dom_foreign)));
    if (foreign_root && !(selfclose)) dom_foreign++;
    return n;
}

static inline void dom_end(u32 tag) {
    dom_txt_node = 0;
    switch (tag) {
        case TG_HTML: case TG_BODY: return;                       /* never closed: trailing content still belongs to the page */
        case TG_HEAD: dom_enter_body(); return;
        case TG_BR: dom_start(TG_BR, dom_attr_count, 0, dom_pool_len, 0); return;
        case TG_P: {
            int i = dom_find(TG_P, SCOPE_BUTTON);
            if (i >= 0) dom_pop_to(i);
            else if (!dom_in_head) dom_insert_elem(TG_P, 0, 0, 0);    /* "</p>" with no <p>: the spec conjures an empty one */
            return;
        }
        case TG_LI: { int i = dom_find(TG_LI, SCOPE_LI); if (i >= 0) dom_pop_to(i); return; }
        case TG_DD: case TG_DT: { int i = dom_find(tag, SCOPE_GENERIC); if (i >= 0) dom_pop_to(i); return; }
        case TG_H1: case TG_H2: case TG_H3: case TG_H4: case TG_H5: case TG_H6: {
            for (int i = (int)dom_sp - 1; i >= 0; i--) {
                u32 t = RD_NODES[dom_stk[i]].tag;
                if (dom_tag_is_heading(t)) { dom_pop_to(i); return; }
                if (dom_scope_stop(t, SCOPE_GENERIC)) return;
            }
            return;
        }
        case TG_TABLE: case TG_TD: case TG_TH: case TG_TR: case TG_TBODY: case TG_THEAD: case TG_TFOOT: case TG_CAPTION: case TG_COLGROUP: {
            int i = dom_find(tag, SCOPE_TABLE);
            if (i >= 0) dom_pop_to(i);
            return;
        }
        case TG_SVG: case TG_MATH: if (dom_foreign > 0) dom_foreign--; /* fallthrough */
        default: break;
    }
    /* block-ish end tags and formatting end tags: close the nearest matching open element in scope (and
     * everything unclosed above it); anything else: walk down, but never reach across a "special" element */
    int i = dom_find(tag, SCOPE_GENERIC);
    if (i >= 0) { dom_pop_to(i); return; }
    switch (tag) {
        case TG_A: case TG_B: case TG_BIG: case TG_CODE: case TG_EM: case TG_FONT: case TG_I: case TG_NOBR: case TG_S:
        case TG_SMALL: case TG_STRIKE: case TG_STRONG: case TG_TT: case TG_U:
            return;
        default: break;
    }
    for (int k = (int)dom_sp - 1; k >= 0; k--) {
        u32 t = RD_NODES[dom_stk[k]].tag;
        if (t == tag) { dom_pop_to(k); return; }
        if (dom_tag_is_special(t)) return;
    }
}

/* ============================================================
 * the tokenizer
 * ============================================================ */
/* case-insensitive search for "</name" at or after i; returns its offset (the '<'), or len if absent */
static inline u32 dom_find_close(const u8 *h, u32 len, u32 i, const char *name) {
    u32 nl = 0; while (name[nl]) nl++;
    for (; i + 2 + nl <= len; i++) {
        if (h[i] != '<' || h[i + 1] != '/') continue;
        u32 k = 0;
        while (k < nl && dom_lc(h[i + 2 + k]) == (u8)name[k]) k++;
        if (k != nl) continue;
        u8 after = (i + 2 + nl < len) ? h[i + 2 + nl] : '>';
        if (dom_is_ws(after) || after == '>' || after == '/') return i;
    }
    return len;
}

/* Parses attributes from h[i..len) until the tag's '>' ; writes kept attributes at the end of RD_ATTRS.
 * Returns the offset just past the '>' and reports selfclose. */
static inline u32 dom_parse_attrs(const u8 *h, u32 len, u32 i, u32 *afirst, u32 *acount, int *selfclose) {
    *afirst = dom_attr_count; *acount = 0; *selfclose = 0;
    for (;;) {
        while (i < len && (dom_is_ws(h[i]) || h[i] == '/')) {
            if (h[i] == '/' && i + 1 < len && h[i + 1] == '>') *selfclose = 1;
            i++;
        }
        if (i >= len) return len;
        if (h[i] == '>') return i + 1;
        u32 ns = i;
        while (i < len && !dom_is_ws(h[i]) && h[i] != '=' && h[i] != '>' && !(h[i] == '/' && i + 1 < len && h[i + 1] == '>')) i++;
        u8 lname[16]; u32 ln = i - ns;
        if (ln > 15) ln = 15;
        for (u32 k = 0; k < ln; k++) lname[k] = dom_lc(h[ns + k]);
        u32 aid = dom_attr_id(lname, ln);
        while (i < len && dom_is_ws(h[i])) i++;
        u32 vs = i, ve = i; int quoted = 0;
        if (i < len && h[i] == '=') {
            i++;
            while (i < len && dom_is_ws(h[i])) i++;
            if (i < len && (h[i] == '"' || h[i] == '\'')) {
                u8 q = h[i++]; vs = i;
                while (i < len && h[i] != q) i++;
                ve = i; if (i < len) i++;
                quoted = 1;
            } else {
                vs = i;
                while (i < len && !dom_is_ws(h[i]) && h[i] != '>') i++;
                ve = i;
            }
        }
        (void)quoted;
        if (aid != AT_NONE && dom_attr_count < RD_ATTR_MAX) {
            rd_attr_t *a = &RD_ATTRS[dom_attr_count];
            a->id = (u8)aid; a->pad = 0; a->voff = dom_pool_len;
            u32 start = dom_pool_len;
            for (u32 k = vs; k < ve && !dom_truncated; ) {
                u32 cp, used;
                u8 c = h[k];
                if (c == '&') { u32 e = dom_entity(h + k + 1, ve - k - 1, &cp, 1); if (e) { k += 1 + e; goto put; } }
                used = dom_utf8(h + k, ve - k, &cp); k += used;
            put:
                if (cp == '\r' || cp == '\n' || cp == '\t' || cp == '\f') cp = ' ';
                if (cp < 0x80) { if (cp >= 0x20 && cp != 0x7F) dom_pool_putc((u8)cp); }
                else { u8 o[4]; u32 m = dom_map_cp(cp, o); for (u32 j = 0; j < m; j++) dom_pool_putc(o[j]); }
            }
            u32 vl = dom_pool_len - start;
            a->vlen = (u16)(vl > 65535 ? 65535 : vl);
            dom_attr_count++; (*acount)++;
        }
    }
}

void dom_parse_run(const u8 *h, u32 len) {
    u32 i = 0;
    while (i < len && !dom_truncated) {
        if (h[i] != '<') {
            u32 j = i;
            while (j < len && h[j] != '<') j++;
            dom_add_text(h + i, j - i, 1);
            i = j;
            continue;
        }
        /* h[i] == '<' */
        if (i + 1 >= len) { dom_add_text((const u8 *)"<", 1, 0); i++; continue; }
        u8 c1 = h[i + 1];
        if (c1 == '!') {
            if (i + 3 < len && h[i + 2] == '-' && h[i + 3] == '-') {              /* <!-- comment --> */
                u32 j = i + 4;
                if (j < len && h[j] == '>') { i = j + 1; continue; }                /* "<!-->" */
                if (j + 1 < len && h[j] == '-' && h[j + 1] == '>') { i = j + 2; continue; }
                while (j + 2 < len && !(h[j] == '-' && h[j + 1] == '-' && (h[j + 2] == '>' || (h[j + 2] == '!' && j + 3 < len && h[j + 3] == '>')))) j++;
                if (j + 2 >= len) { i = len; continue; }
                i = j + (h[j + 2] == '>' ? 3 : 4);
                continue;
            }
            u32 j = i + 2;                                                          /* doctype / CDATA / bogus comment */
            while (j < len && h[j] != '>') j++;
            i = j < len ? j + 1 : len;
            continue;
        }
        if (c1 == '?') { u32 j = i + 2; while (j < len && h[j] != '>') j++; i = j < len ? j + 1 : len; continue; }
        if (c1 == '/') {
            if (i + 2 < len && dom_is_alpha(h[i + 2])) {
                u32 j = i + 2, ns = j;
                while (j < len && !dom_is_ws(h[j]) && h[j] != '/' && h[j] != '>') j++;
                u8 nm[16]; u32 nn = j - ns; if (nn > 15) nn = 15;
                for (u32 k = 0; k < nn; k++) nm[k] = dom_lc(h[ns + k]);
                u32 tag = dom_tag_id(nm, nn);
                while (j < len && h[j] != '>') j++;                                 /* attributes on end tags are ignored */
                i = j < len ? j + 1 : len;
                dom_end(tag);
                continue;
            }
            if (i + 2 < len && h[i + 2] == '>') { i += 3; continue; }               /* "</>" */
            u32 j = i + 2; while (j < len && h[j] != '>') j++;                       /* bogus comment */
            i = j < len ? j + 1 : len;
            continue;
        }
        if (!dom_is_alpha(c1)) { dom_add_text((const u8 *)"<", 1, 0); i++; continue; }   /* a lone '<' is just text */

        /* start tag */
        u32 j = i + 1, ns = j;
        while (j < len && !dom_is_ws(h[j]) && h[j] != '/' && h[j] != '>') j++;
        u8 nm[16]; u32 nn = j - ns; if (nn > 15) nn = 15;
        for (u32 k = 0; k < nn; k++) nm[k] = dom_lc(h[ns + k]);
        u32 tag = dom_tag_id(nm, nn);
        if (tag == TG_UNKNOWN && h[ns] == 'i' && nn == 5 && nm[0] == 'i' && nm[1] == 'm' && nm[2] == 'a' && nm[3] == 'g' && nm[4] == 'e') tag = TG_IMG;
        u32 pool_mark = dom_pool_len, afirst, acount; int selfclose;
        j = dom_parse_attrs(h, len, j, &afirst, &acount, &selfclose);
        i = j;
        if (tag == TG_PRE || tag == TG_LISTING || tag == TG_TEXTAREA) dom_skip_lf = 0;
        u32 el = dom_start(tag, afirst, acount, pool_mark, selfclose);
        if (tag == TG_PRE || tag == TG_LISTING) dom_skip_lf = 1;
        int raw = dom_tag_rawness(tag);
        if (tag == TG_PLAINTEXT && el) {                                              /* everything after it is text, forever */
            dom_add_text(h + i, len - i, 0);
            i = len;
            continue;
        }
        if (raw && el && !(selfclose && dom_foreign)) {
            u32 k = dom_find_close(h, len, i, rd_tag_names[tag]);
            if (tag == TG_TEXTAREA) dom_skip_lf = 1;
            if (k > i) {
                dom_skip_lf = (tag == TG_TEXTAREA);
                if (raw == 2) dom_add_text(h + i, k - i, 1);
                else {
                    if (dom_in_head) { /* style/script in head: already there */ }
                    for (u32 q = i; q < k && !dom_truncated; q++) {                    /* raw text: bytes verbatim */
                        u8 c = h[q];
                        if (c == '\r') { if (q + 1 < k && h[q + 1] == '\n') continue; c = '\n'; }
                        dom_text_byte(c);
                    }
                }
            }
            dom_skip_lf = 0;
            u32 q = k;
            while (q < len && h[q] != '>') q++;
            i = q < len ? q + 1 : len;
            dom_txt_node = 0;
            dom_end(tag);
        }
    }
    dom_txt_node = 0;
}

/* The page's <title>, or "" -- the first title element's first text node, copied into `out` (NUL-terminated). */
void dom_title(char *out, u32 outsz) {
    out[0] = 0;
    for (u32 n = 1; n < dom_node_count; n++) {
        rd_node_t *e = &RD_NODES[n];
        if (e->kind != RDK_ELEM || e->tag != TG_TITLE) continue;
        u32 c = e->first, o = 0; int sp = 0;
        while (c && o + 1 < outsz) {
            if (RD_NODES[c].kind == RDK_TEXT) {
                for (u32 k = 0; k < RD_NODES[c].b && o + 1 < outsz; k++) {
                    u8 b = RD_POOL[RD_NODES[c].a + k];
                    if (dom_is_ws(b)) { sp = 1; continue; }
                    if (sp && o) out[o++] = ' ';
                    sp = 0;
                    if (o + 1 < outsz) out[o++] = (char)(b == 0x01 ? ' ' : b);
                }
            }
            c = RD_NODES[c].next;
        }
        out[o] = 0;
        return;
    }
}

