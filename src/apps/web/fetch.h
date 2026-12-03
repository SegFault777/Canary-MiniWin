/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_WEB_FETCH_H
#define MW_APPS_WEB_FETCH_H
#include "apps/web/state.h"
#include "kernel/types.h"

/* apps/web/fetch.h -- starting a fetch: DNS, connect, HTTP/HTTPS transport selection, redirects.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

void web_connect(u32 ip);

void web_begin_transport(void);

/* ---- the history behind the Back and Forward buttons: the last WEB_HIST_N loads (a new load forgets the pages ahead of the current one) ---- */
#define WEB_HIST_N 8
typedef struct { u8 https; u16 port; char host[WEB_URLBAR_MAXLEN + 1]; char path[WEB_PATH_MAX]; } web_hist_t;

extern int web_hist_replace;

extern int web_stopped;

/* The ONE place a page load starts -- from the URL bar, a bookmark, a clicked link, or a redirect. */
void web_start_fetch(int https, const char *host, u16 port, const char *path);

/* Follows a link (or anything else carrying an href) from the current page. */
void web_navigate_ref(const char *ref);

void web_go_url(void);

int web_ct_has(const char *ct, const char *word);

/* ---- what the toolbar buttons do ---- */
int web_busy(void);
void web_stop(void);
void web_set_urlbar_text(const char *s);
int web_can_back(void);
int web_can_forward(void);
void web_hist_go(int d);
#define WEB_HOME_URL "https://lite.duckduckgo.com/lite/"
void web_home(void);

/* A site of the Links list: loads it and shows its address in the Address row. */
void web_go_link(int site);

/* MiniWeb was just opened: with nothing loaded yet it starts on the home page (DuckDuckGo lite) instead of an empty window. */
void web_opened(void);

#endif
