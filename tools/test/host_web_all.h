/* SPDX-License-Identifier: GPL-3.0-only */
/* The MiniWeb engine (HTML parser, CSS, layout, renderer) and the pieces of the font and image code it needs, compiled into a host test's
 * own translation unit. Since 1.1-alpha-15 a module is a header + a .c, so including render.h no longer brings the code along. Include
 * rd_host.h first. */
#ifndef HOST_WEB_ALL_H
#define HOST_WEB_ALL_H
#include "../../src/gfx/font/font_kern.c"
#include "../../src/gfx/img.c"
#include "../../src/web/dom.c"
#include "../../src/web/css.c"
#include "../../src/web/layout.c"
#include "../../src/web/render.c"
#endif
