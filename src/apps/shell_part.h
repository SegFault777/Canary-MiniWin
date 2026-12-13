/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHELL_PART_H
#define SHELL_PART_H
#include "drivers/storage/storage.h"
#include "kernel/types.h"

/* shell_part.h -- MiniShell's `part` command: look at, format, mount, check and (on MBR disks) edit the partitions of the
 * storage devices this kernel drives, and the `usb` listing.
 *
 *   part list                     every disk, its partitions, what filesystem is on them
 *   part info <id>                one partition or whole disk in detail
 *   part format <id>              lay a fresh MWFS filesystem over it (asks YES; erases it)
 *   part mount <id>               make it appear as /mnt/<id>
 *   part unmount <id>             take /mnt/<id> away again
 *   part check <id> [fix]         verify the filesystem; with `fix`, give back what a crash left behind
 *   part create <id> [mb]         new primary MBR partition in free space (number 1-4, default: the largest gap)
 *   part delete <id>              remove an MBR partition entry (asks YES; the data is not touched but unreachable)
 *   part set <id> active|inactive|type <hex>   the bootable flag / the type byte of an MBR entry
 *   part merge <id1> <id2>        join two neighbouring MBR partitions into one (asks YES; erases both)
 *
 * <id> is the same id os-inst uses: <type><disk><2-digit partition>, "sata102", "ide200" (00 = the whole disk).
 * Writing a partition table is only ever done on MBR disks, only to primary entries 1-4, and never touches anything that
 * overlaps the installation MiniWin is running from. GPT disks and extended/logical partitions can be listed, formatted and
 * mounted, not edited. */

#define PART_NEW_TYPE   0xDA            /* "non-file-system data": what `part create` marks new partitions with */
#define PART_MAX_VOL    (16u * 1024u * 1024u)   /* sectors of a volume `part format` writes (8 GB): the rest of a bigger target stays unused */

typedef struct { int active; int owner; int op; char id1[16], id2[16]; st_target_t t1, t2; } part_pending_t;
enum { PART_OP_NONE = 0, PART_OP_FORMAT, PART_OP_DELETE, PART_OP_MERGE };
extern part_pending_t part_pending;

/* Syntax + existence of an id -> a target, WITHOUT the "big enough to install MiniWin" rule st_resolve has (a data volume
 * can be small). allow_boot = 0 refuses anything overlapping the running installation. */
int part_resolve(const char *s, st_target_t *t, int allow_boot);

/* Where an MWFS volume would be inside a target: at its very start (a data volume), or at MW_ROOTFS_LBA (a MiniWin
 * installation's root volume). 0 = none, 1 = data volume, 2 = installed system. */
int part_find_volume(const st_target_t *t, u32 *vbase, u32 *vsectors);

/* ---------------------------------------------------------------- MBR editing */
#define MBR_ENTRY(m, i) ((m) + 446 + 16 * (i))

/* The YES that follows format / delete / merge. */
void part_exec_pending(void);

void term_cmd_part(const char *c, const char *a, const char *b, const char *d);

/* `usb`: what the USB stack found. */
void term_cmd_usb(void);
#endif
