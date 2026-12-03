/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_APPS_WEB_ADDRESS_H
#define MW_APPS_WEB_ADDRESS_H
#include "kernel/types.h"

/* apps/web/address.h -- turning typed text, redirects and clicked links into (scheme, host, port, path).
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

/* ---- addresses: turning typed text, redirects and clicked links into (scheme, host, port, path) ---- */

/* "host:8080" -> host "host", port 8080 (port left at 0 if absent). Also drops any "user@" prefix. */
void web_split_port(char *host, u16 *port);

/* Resolves `ref` against the page currently shown, the way a browser resolves a link or a Location:
 * header. Handles absolute URLs, scheme-relative ("//host/path" -- exactly what DuckDuckGo Lite's
 * result links look like), absolute paths, ?query-only and plain relative paths. Returns 0 for
 * anything that isn't HTTP(S) (mailto:, javascript:, ...). */
int web_resolve_ref(const char *ref, int *https, char *host, u32 host_sz, u16 *port, char *path, u32 path_sz);

#endif
