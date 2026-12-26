/* SPDX-License-Identifier: GPL-3.0-only */
/* mwpm.h -- `mwpm`, the MiniWin Package Manager, in MiniShell (1.1-alpha-15-ad): update, search, info, install, remove, upgrade. */
#ifndef MWPM_H
#define MWPM_H

void term_cmd_mwpm(const char *op, const char *arg);
void mwpm_poll(void);                /* every main-loop pass: the download of `mwpm update` */
int  mwpm_busy(void);                /* the network and the response buffer are mwpm's right now */
void mwpm_abort(void);               /* somebody else needs the network (MiniWeb starts a load) */

#endif
