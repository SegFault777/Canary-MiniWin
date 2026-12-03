/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef JS_DOM_H
#define JS_DOM_H
#include "kernel/types.h"
#include "web/js.h"
#include "net/core/netclock.h"

/* ============================================================
 * js_dom.h -- the glue between js.h (the language) and dom.h/render.h (the page).
 *
 * `document`, elements, text nodes, classList, style, events, timers, alert(). The model is deliberately small:
 *   - a JS "element" is a JK_ELEM object whose .a is the DOM node index; the same node can have many wrappers and
 *     ===  compares the node, not the wrapper. `flags` says what it is: 0 element, 1 classList, 2 style.
 *   - changing the page = editing the same node/attr/pool arrays the parser filled, then telling the layout engine
 *     (L.pool_mark moves up so the new text survives the next layout, rd_invalidate() forces that layout).
 *   - a handler that throws gets one line on the serial log and the page keeps living. We are not savages.
 *
 * Not here: external <script src> (the fetch is asynchronous and the page is long since parsed), dataset, getComputedStyle,
 * mouse/keyboard events other than click/input/change/submit/load, and layout queries (offsetWidth & friends).
 * ============================================================ */

#define JD_WINDOW 0x00FFFFFFu                       /* pseudo node id for window-level listeners (node 0 is the document) */
enum { JD_GETBYID = 1000, JD_QS, JD_QSA, JD_BYTAG, JD_BYCLASS, JD_CREATE, JD_CREATETEXT, JD_ADDL, JD_REML, JD_APPEND, JD_REMOVECHILD, JD_REMOVE,
       JD_INSERTB, JD_GETATTR, JD_SETATTR, JD_REMATTR, JD_HASATTR, JD_CLICK, JD_FOCUS, JD_BLUR, JD_PREVENT, JD_STOP, JD_CADD, JD_CREM, JD_CTOG,
       JD_CHAS, JD_WRITE, JD_SETPROP, JD_GETPROP, JD_REMPROP, JD_CONTAINS };
enum { JE_NONE, JE_CLICK, JE_INPUT, JE_CHANGE, JE_SUBMIT, JE_LOAD, JE_DCL };

extern int js_dom_active;

extern char js_alert_text[96]; extern int js_alert_new;

#define JD_MAXL 96
typedef struct { u32 node; u8 type, inl, used, pad; jv fn; } jlis;

/* ---------------------------------------------------------------- selectors: tag #id .class [attr] [attr=v], descendant and > combinators, commas */
typedef struct { char tag[14], id[28], cls[28], attr[12], aval[24]; u8 hasattr, comb, bad; } jsel;
#define JD_SELMAX 6

/* ---------------------------------------------------------------- properties of elements (document, window and event objects included) */
enum { PR_ID = 1, PR_CLASSNAME, PR_TAG, PR_TEXT, PR_HTML, PR_VALUE, PR_CHECKED, PR_PARENT, PR_CHILDREN, PR_CHILDNODES, PR_FIRST, PR_LAST, PR_NEXT, PR_PREV, PR_STYLE,
       PR_CLASSLIST, PR_HIDDEN, PR_NODETYPE, PR_BODY, PR_HEAD, PR_DOCEL, PR_TITLE, PR_READY, PR_INNERW, PR_INNERH, PR_COOKIE, PR_DISABLED, PR_FIRSTEL, PR_LASTEL,
       PR_NEXTEL, PR_PREVEL, PR_DOC, PR_NODEVAL, PR_ONX };
typedef struct { const char *n; u16 c; } js_dom_props_s;

typedef struct { const char *n; u16 c; } js_dom_meths_s;

/* the page has been parsed: spin up the engine if the page wants it, run every inline <script>, announce DOMContentLoaded and load */
void js_dom_load(const char *host, const char *path);
void js_dom_tick(void);

int js_dom_click(u32 node);
int js_dom_submit(u32 form);
void js_dom_input(u32 node);
void js_dom_change(u32 node);
#endif
