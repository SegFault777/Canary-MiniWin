/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UI_COMPOSE_H
#define MW_UI_COMPOSE_H

/* ui/compose.h -- frame composition: the order everything is drawn in.
 * (Split out of kernel.c in pre-29; it is still one translation unit, so modules are included by
 * kernel.c in dependency order -- see the module map there.) */

void render_frame(int mouse_x, int mouse_y, const char *status_msg);

#endif
