/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_WEB_PAGE_H
#define MW_APPS_WEB_PAGE_H
#include "kernel/types.h"

/* apps/web/page.h -- the finished response -> page: content-type handling, redirects, link queries, polling.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* copies an attribute into a C string (empty if absent) */
void web_attr_copy(u32 node, u32 id, char *out, u32 cap);

#ifdef MW_AUTOTEST_URL
#include "web/dom.h"
#include "web/layout.h"
#include "web/render.h"
#include "apps/web/state.h"
/* ---- little queries over the parsed page (the self-test and link following use them) ---- */
static int web_node_is_link(u32 n) { return RD_NODES[n].kind == RDK_ELEM && RD_NODES[n].tag == TG_A && dom_has_attr(n, AT_HREF); }
static u32 web_link_count(void) {
    u32 c = 0;
    for (u32 n = 1; n < dom_node_count; n++) if (web_node_is_link(n)) c++;
    return c;
}
static const char *web_nth_href(u32 nth) {
    static char buf[WEB_PATH_MAX];
    buf[0] = 0;
    for (u32 n = 1; n < dom_node_count; n++) {
        if (!web_node_is_link(n)) continue;
        if (nth-- == 0) { web_attr_copy(n, AT_HREF, buf, sizeof(buf)); break; }
    }
    return buf;
}
static u32 web_text_bytes(void) {
    rd_relayout(620, 400, 1);                       /* (the real window re-lays out on its next draw) */
    u32 t = 0;
    for (u32 i = 0; i < L.n; i++) if (RD_ITEMS[i].kind == DL_TEXT) t += RD_ITEMS[i].len;
    rd_invalidate();
    return t;
}
#endif /* MW_AUTOTEST_URL */

/* The full address a link on the shown page points to (relative links resolved); 0 = not a web address or too long. */
int web_ref_to_url(const char *ref, char *u, u32 cap);

void web_poll(void);

#endif
