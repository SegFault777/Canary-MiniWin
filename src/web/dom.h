/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef DOM_H
#define DOM_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"

/* ============================================================
 * dom.h -- the front half of MiniWeb's HTML5 engine: bytes in, a
 * tree of nodes out.
 *
 *   1. TOKENIZER: walks the HTML byte stream the way the HTML5 spec's
 *      tokenizer does -- tags, attributes (double-quoted, single-quoted
 *      and the unquoted kind that sloppy sites love), comments,
 *      doctypes, character references (&amp; &#169; &#xA9;), and the
 *      "raw text" elements (<script>, <style>, <title>, <textarea>...)
 *      whose contents are NOT markup no matter how much they look like it.
 *   2. TREE BUILDER: a deliberately *simplified* HTML5 tree construction.
 *      It knows the void elements (<br>, <img>...), supplies the
 *      implied <html>/<head>/<body>, closes a <p> when a block shows up,
 *      closes <li>/<dd>/<dt>/<option>/<tr>/<td> when their next sibling
 *      starts, and resolves end tags with the spec's "scope" idea so
 *      a stray </div> can't tear down a table it doesn't own. What it
 *      does NOT do: the adoption-agency algorithm (misnested <b><i></b>
 *      is repaired by the simple rule, not the 40-step one), foster
 *      parenting (text dumped inside <table> stays inside it), or
 *      scripting. Real pages survive this; the HTML5 conformance suite
 *      would weep.
 *
 * MEMORY: no malloc here, same as everywhere in this kernel. Nodes,
 * attributes and text live in fixed arenas (memmap.h gives kernel
 * builds a slab of high RAM; host tests supply plain arrays by
 * defining RD_NODES etc. before including this file). When an arena
 * fills up, parsing stops cleanly and `dom_truncated` is set -- the
 * half-built tree is still a valid tree.
 *
 * TEXT: stored as bytes in the pool, already reduced to what the
 * bitmap fonts can draw: ASCII as itself, Hangul as its 3-byte UTF-8
 * form, everything else mapped to an ASCII look-alike (curly quotes
 * -> straight, e-acute -> e, the euro sign -> E ...) or '?'. So every
 * byte >= 0xE0 in the pool starts a 3-byte Hangul cell, and "length in
 * cells" is a trivial scan. U+00A0 (nbsp) is stored as 0x01: a space
 * that does not collapse and does not break.
 * ============================================================ */

#ifndef RD_NODES
#include "arch/i386/mm/memmap.h"
#define RD_NODE_MAX   MW_RD_NODE_MAX
#define RD_ATTR_MAX   MW_RD_ATTR_MAX
#define RD_POOL_SIZE  MW_RD_POOL_SIZE
#define RD_NODES ((rd_node_t *)MW_RD_NODES_ADDR)
#define RD_ATTRS ((rd_attr_t *)MW_RD_ATTRS_ADDR)
#define RD_POOL  ((u8 *)MW_RD_POOL_ADDR)
#endif

/* ---- tags: one X-macro list so the enum and the name table can never drift apart ---- */
#define RD_TAG_LIST(X) \
 X(A,"a") X(ABBR,"abbr") X(ADDRESS,"address") X(AREA,"area") X(ARTICLE,"article") X(ASIDE,"aside") X(AUDIO,"audio") \
 X(B,"b") X(BASE,"base") X(BDI,"bdi") X(BDO,"bdo") X(BIG,"big") X(BLOCKQUOTE,"blockquote") X(BODY,"body") X(BR,"br") X(BUTTON,"button") \
 X(CANVAS,"canvas") X(CAPTION,"caption") X(CENTER,"center") X(CITE,"cite") X(CODE,"code") X(COL,"col") X(COLGROUP,"colgroup") \
 X(DATA,"data") X(DATALIST,"datalist") X(DD,"dd") X(DEL,"del") X(DETAILS,"details") X(DFN,"dfn") X(DIALOG,"dialog") X(DIR,"dir") X(DIV,"div") X(DL,"dl") X(DT,"dt") \
 X(EM,"em") X(EMBED,"embed") X(FIELDSET,"fieldset") X(FIGCAPTION,"figcaption") X(FIGURE,"figure") X(FONT,"font") X(FOOTER,"footer") X(FORM,"form") X(FRAME,"frame") X(FRAMESET,"frameset") \
 X(H1,"h1") X(H2,"h2") X(H3,"h3") X(H4,"h4") X(H5,"h5") X(H6,"h6") X(HEAD,"head") X(HEADER,"header") X(HGROUP,"hgroup") X(HR,"hr") X(HTML,"html") \
 X(I,"i") X(IFRAME,"iframe") X(IMG,"img") X(INPUT,"input") X(INS,"ins") X(KBD,"kbd") X(LABEL,"label") X(LEGEND,"legend") X(LI,"li") X(LINK,"link") X(LISTING,"listing") \
 X(MAIN,"main") X(MAP,"map") X(MARK,"mark") X(MARQUEE,"marquee") X(MATH,"math") X(MENU,"menu") X(META,"meta") X(METER,"meter") \
 X(NAV,"nav") X(NOBR,"nobr") X(NOEMBED,"noembed") X(NOFRAMES,"noframes") X(NOSCRIPT,"noscript") \
 X(OBJECT,"object") X(OL,"ol") X(OPTGROUP,"optgroup") X(OPTION,"option") X(OUTPUT,"output") \
 X(P,"p") X(PARAM,"param") X(PICTURE,"picture") X(PLAINTEXT,"plaintext") X(PRE,"pre") X(PROGRESS,"progress") \
 X(Q,"q") X(RP,"rp") X(RT,"rt") X(RUBY,"ruby") X(S,"s") X(SAMP,"samp") X(SCRIPT,"script") X(SEARCH,"search") X(SECTION,"section") X(SELECT,"select") \
 X(SLOT,"slot") X(SMALL,"small") X(SOURCE,"source") X(SPAN,"span") X(STRIKE,"strike") X(STRONG,"strong") X(STYLE,"style") X(SUB,"sub") X(SUMMARY,"summary") X(SUP,"sup") X(SVG,"svg") \
 X(TABLE,"table") X(TBODY,"tbody") X(TD,"td") X(TEMPLATE,"template") X(TEXTAREA,"textarea") X(TFOOT,"tfoot") X(TH,"th") X(THEAD,"thead") X(TIME,"time") X(TITLE,"title") X(TR,"tr") X(TRACK,"track") X(TT,"tt") \
 X(U,"u") X(UL,"ul") X(VAR,"var") X(VIDEO,"video") X(WBR,"wbr") X(XMP,"xmp")

enum {
    TG_NONE = 0,
    TG_UNKNOWN,                       /* <my-widget>, <path>, <g>, ... : parsed fine, styled as a plain inline */
#define X(id, nm) TG_##id,
    RD_TAG_LIST(X)
#undef X
    TG__COUNT
};

extern const char *const rd_tag_names[TG__COUNT];

/* ---- attributes: only the ones the engine acts on are kept (data-*, aria-*, and every on* attribute that is not
 * onclick/oninput/onchange/onsubmit/onload are dropped on the floor, which also keeps 200KB of inline-JSON-in-attributes
 * from eating the pool). The five on* ones are kept because js.h compiles them into event handlers. ---- */
#define RD_ATTR_LIST(X) \
 X(ID,"id") X(CLASS,"class") X(HREF,"href") X(SRC,"src") X(ALT,"alt") X(STYLE,"style") X(TYPE,"type") X(VALUE,"value") \
 X(NAME,"name") X(COLSPAN,"colspan") X(ROWSPAN,"rowspan") X(WIDTH,"width") X(HEIGHT,"height") X(ALIGN,"align") X(VALIGN,"valign") \
 X(BGCOLOR,"bgcolor") X(COLOR,"color") X(SIZE,"size") X(COLS,"cols") X(ROWS,"rows") X(BORDER,"border") X(CELLPADDING,"cellpadding") \
 X(CELLSPACING,"cellspacing") X(PLACEHOLDER,"placeholder") X(CHECKED,"checked") X(SELECTED,"selected") X(DISABLED,"disabled") \
 X(HIDDEN,"hidden") X(OPEN,"open") X(TARGET,"target") X(TITLE,"title") X(ACTION,"action") X(METHOD,"method") X(FOR,"for") \
 X(FACE,"face") X(NOWRAP,"nowrap") X(TEXT,"text") X(LINK,"link") X(MAXLENGTH,"maxlength") X(READONLY,"readonly") X(REL,"rel") \
 X(MEDIA,"media") X(START,"start") X(BACKGROUND,"background") X(HSPACE,"hspace") X(VSPACE,"vspace") X(ROLE,"role") X(LANG,"lang") \
 X(MAX,"max") X(MIN,"min") X(LOW,"low") X(HIGH,"high") X(OPTIMUM,"optimum") \
 X(HTTP_EQUIV,"http-equiv") X(CONTENT,"content") \
 X(ONCLICK,"onclick") X(ONINPUT,"oninput") X(ONCHANGE,"onchange") X(ONSUBMIT,"onsubmit") X(ONLOAD,"onload")

enum {
    AT_NONE = 0,
#define X(id, nm) AT_##id,
    RD_ATTR_LIST(X)
#undef X
    AT__COUNT
};
extern const char *const rd_attr_names[AT__COUNT];

typedef struct { u8 id; u8 pad; u16 vlen; u32 voff; } rd_attr_t;      /* 8 bytes */

#define RDK_NONE 0
#define RDK_DOC  1
#define RDK_ELEM 2
#define RDK_TEXT 3

/* node 0 is the document; 0 also means "no node" in every link field */
typedef struct {
    u32 parent, first, last, next;
    u32 a;      /* text: pool offset of its bytes      element: index of its first attribute */
    u32 b;      /* text: byte length                   element: attribute count */
    u8  kind, tag;
    u16 flags;
    u32 aux;    /* the layout engine's scratch (cached intrinsic widths) */
} rd_node_t;

#define DOMF_NONE 0

/* ---- the document ---- */
extern u32 dom_node_count;
extern u32 dom_attr_count;
extern u32 dom_pool_len;
extern int dom_truncated;
extern u32 dom_html;
extern u32 dom_head;
extern u32 dom_body;

#define DOM_STACK_MAX 192
extern u32 dom_stk[DOM_STACK_MAX];
extern u32 dom_sp;
extern int dom_in_head;
extern u32 dom_txt_node;
extern int dom_skip_lf;
extern int dom_foreign;

static inline int dom_is_ws(u8 c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }
static inline u8  dom_lc(u8 c) { return (c >= 'A' && c <= 'Z') ? (u8)(c + 32) : c; }
static inline int dom_is_alpha(u8 c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
static inline int dom_is_alnum(u8 c) { return dom_is_alpha(c) || (c >= '0' && c <= '9'); }

/* ---- tag classification ---- */
static inline int dom_tag_is_void(u32 t) {
    switch (t) {
        case TG_AREA: case TG_BASE: case TG_BR: case TG_COL: case TG_EMBED: case TG_HR: case TG_IMG: case TG_INPUT:
        case TG_LINK: case TG_META: case TG_PARAM: case TG_SOURCE: case TG_TRACK: case TG_WBR: case TG_FRAME:
            return 1;
        default: return 0;
    }
}

static inline int dom_tag_is_heading(u32 t) { return t >= TG_H1 && t <= TG_H6; }

static inline int dom_tag_is_headish(u32 t) {
    switch (t) {
        case TG_TITLE: case TG_META: case TG_LINK: case TG_STYLE: case TG_SCRIPT: case TG_BASE: case TG_NOSCRIPT: case TG_TEMPLATE:
            return 1;
        default: return 0;
    }
}
/* raw-text elements: 1 = RAWTEXT (no entities), 2 = RCDATA (entities decoded) */
static inline int dom_tag_rawness(u32 t) {
    switch (t) {
        case TG_SCRIPT: case TG_STYLE: case TG_XMP: case TG_IFRAME: case TG_NOEMBED: case TG_NOFRAMES: return 1;
        case TG_TITLE: case TG_TEXTAREA: return 2;
        default: return 0;
    }
}

static inline u32 dom_tag_id(const u8 *name, u32 n) {
    if (n == 0 || n > 12) return TG_UNKNOWN;
    for (u32 t = TG_A; t < TG__COUNT; t++) {
        const char *s = rd_tag_names[t];
        u32 i = 0;
        while (i < n && s[i] && (u8)s[i] == name[i]) i++;
        if (i == n && s[i] == 0) return t;
    }
    return TG_UNKNOWN;
}
static inline u32 dom_attr_id(const u8 *name, u32 n) {
    if (n == 0 || n > 12) return AT_NONE;
    for (u32 t = 1; t < AT__COUNT; t++) {
        const char *s = rd_attr_names[t];
        u32 i = 0;
        while (i < n && s[i] && (u8)s[i] == name[i]) i++;
        if (i == n && s[i] == 0) return t;
    }
    return AT_NONE;
}

/* ---- attribute lookup (used by the CSS matcher and the layout engine) ---- */
static inline int dom_attr_find(u32 node, u32 id) {
    rd_node_t *n = &RD_NODES[node];
    if (n->kind != RDK_ELEM) return -1;
    for (u32 i = 0; i < n->b; i++) if (RD_ATTRS[n->a + i].id == id) return (int)(n->a + i);
    return -1;
}
static inline const u8 *dom_attr(u32 node, u32 id, u32 *len) {
    int i = dom_attr_find(node, id);
    if (i < 0) { if (len) *len = 0; return 0; }
    if (len) *len = RD_ATTRS[i].vlen;
    return RD_POOL + RD_ATTRS[i].voff;
}
static inline int dom_has_attr(u32 node, u32 id) { return dom_attr_find(node, id) >= 0; }

/* ============================================================
 * characters
 * ============================================================ */
static inline void dom_pool_putc(u8 c) {
    if (dom_pool_len + 8 < RD_POOL_SIZE) RD_POOL[dom_pool_len++] = c; else dom_truncated = 1;
}

static inline int dom_is_hangul(u32 cp) {
    return (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0x1100 && cp <= 0x11FF) || (cp >= 0x3130 && cp <= 0x318F);
}

/* Maps one Unicode code point to the bytes stored in the pool; returns the count (0..4). */
u32 dom_map_cp(u32 cp, u8 *out);

/* named character references, the ones real pages actually use */
typedef struct { const char *name; u16 cp; } dom_ent_t;

static inline int dom_name_eq(const u8 *s, u32 n, const char *lit) {
    u32 i = 0;
    for (; lit[i]; i++) if (i >= n || s[i] != (u8)lit[i]) return 0;
    return i == n;
}

/* ============================================================
 * nodes
 * ============================================================ */
static inline u32 dom_new_node(u8 kind, u8 tag) {
    if (dom_node_count >= RD_NODE_MAX) { dom_truncated = 1; return 0; }
    u32 i = dom_node_count++;
    rd_node_t *n = &RD_NODES[i];
    n->parent = n->first = n->last = n->next = 0; n->a = n->b = 0;
    n->kind = kind; n->tag = tag; n->flags = 0; n->aux = 0;
    return i;
}
static inline void dom_append(u32 parent, u32 child) {
    rd_node_t *p = &RD_NODES[parent], *c = &RD_NODES[child];
    c->parent = parent; c->next = 0;
    if (p->last) RD_NODES[p->last].next = child; else p->first = child;
    p->last = child;
}
static inline u32 dom_cur(void) { return dom_sp ? dom_stk[dom_sp - 1] : 0; }
static inline u32 dom_cur_tag(void) { return dom_sp ? RD_NODES[dom_stk[dom_sp - 1]].tag : 0; }

static inline void dom_reset(void) {
    dom_node_count = 0; dom_attr_count = 0; dom_pool_len = 0; dom_truncated = 0;
    dom_sp = 0; dom_in_head = 1; dom_txt_node = 0; dom_skip_lf = 0; dom_foreign = 0;
    dom_new_node(RDK_DOC, 0);
    dom_html = dom_new_node(RDK_ELEM, TG_HTML); dom_append(0, dom_html);
    dom_head = dom_new_node(RDK_ELEM, TG_HEAD); dom_append(dom_html, dom_head);
    dom_body = dom_new_node(RDK_ELEM, TG_BODY); dom_append(dom_html, dom_body);
    dom_stk[dom_sp++] = dom_html;
    dom_stk[dom_sp++] = dom_head;
}

static inline void dom_enter_body(void) {
    if (!dom_in_head) return;
    dom_in_head = 0;
    dom_sp = 0;
    dom_stk[dom_sp++] = dom_html;
    dom_stk[dom_sp++] = dom_body;
}

static inline int dom_in_pre(void) {
    for (u32 i = dom_sp; i > 0; i--) {
        u32 t = RD_NODES[dom_stk[i - 1]].tag;
        if (t == TG_PRE || t == TG_XMP || t == TG_TEXTAREA || t == TG_LISTING || t == TG_PLAINTEXT) return 1;
    }
    return 0;
}

/* Appends h[0..n) as text to the current element. `decode` = resolve character references. */
void dom_add_text(const u8 *h, u32 n, int decode);

/* ============================================================
 * the open-element stack: scope searches
 * ============================================================ */
#define SCOPE_GENERIC 0
#define SCOPE_BUTTON  1
#define SCOPE_LI      2
#define SCOPE_TABLE   3
static inline int dom_scope_stop(u32 t, int kind) {
    switch (kind) {
        case SCOPE_TABLE: return t == TG_HTML || t == TG_TABLE || t == TG_TEMPLATE;
        case SCOPE_BUTTON: if (t == TG_BUTTON) return 1; /* fallthrough */
        case SCOPE_LI: if (kind == SCOPE_LI && (t == TG_OL || t == TG_UL)) return 1; /* fallthrough */
        default:
            return t == TG_HTML || t == TG_TABLE || t == TG_TD || t == TG_TH || t == TG_CAPTION || t == TG_MARQUEE ||
                   t == TG_OBJECT || t == TG_TEMPLATE;
    }
}
/* returns the stack index of the nearest open `tag` before a scope boundary, or -1 */
static inline int dom_find(u32 tag, int kind) {
    for (int i = (int)dom_sp - 1; i >= 0; i--) {
        u32 t = RD_NODES[dom_stk[i]].tag;
        if (t == tag) return i;
        if (dom_scope_stop(t, kind)) return -1;
    }
    return -1;
}
static inline void dom_pop_to(int idx) { if (idx >= 0 && (u32)idx < dom_sp) dom_sp = (u32)idx; }

static inline u32 dom_insert_elem(u32 tag, u32 afirst, u32 acount, int push) {
    u32 n = dom_new_node(RDK_ELEM, (u8)tag);
    if (!n) return 0;
    RD_NODES[n].a = afirst; RD_NODES[n].b = acount;
    dom_append(dom_cur(), n);
    if (push && dom_sp < DOM_STACK_MAX) dom_stk[dom_sp++] = n;
    return n;
}

/* ============================================================
 * tree construction: one start tag / one end tag at a time
 * ============================================================ */
static inline void dom_close_p(void) { int i = dom_find(TG_P, SCOPE_BUTTON); if (i >= 0) dom_pop_to(i); }

void dom_parse_run(const u8 *h, u32 len);
static inline void dom_parse(const u8 *h, u32 len) { dom_reset(); dom_parse_run(h, len); }

/* Parses `h` as a fragment and appends the result to `parent` (innerHTML, document.write, insertAdjacentHTML...).
 * The open-element stack is swapped for one that holds only `parent`, the tokenizer runs exactly as it does for a page,
 * and the old stack comes back afterwards. Nothing here is the spec's fragment algorithm; it is the page parser
 * wearing a fake moustache, and it fools everyone who matters. */
static inline void dom_parse_fragment(u32 parent, const u8 *h, u32 len) {
    u32 sv_stk[DOM_STACK_MAX], sv_sp = dom_sp;
    int sv_head = dom_in_head, sv_skip = dom_skip_lf, sv_for = dom_foreign;
    for (u32 i = 0; i < DOM_STACK_MAX; i++) sv_stk[i] = dom_stk[i];
    dom_sp = 0; dom_stk[dom_sp++] = parent;
    dom_in_head = 0; dom_txt_node = 0; dom_skip_lf = 0; dom_foreign = 0;
    dom_parse_run(h, len);
    for (u32 i = 0; i < DOM_STACK_MAX; i++) dom_stk[i] = sv_stk[i];
    dom_sp = sv_sp; dom_in_head = sv_head; dom_skip_lf = sv_skip; dom_foreign = sv_for; dom_txt_node = 0;
}

/* The page's <title>, or "" -- the first title element's first text node, copied into `out` (NUL-terminated). */
void dom_title(char *out, u32 outsz);

#endif
