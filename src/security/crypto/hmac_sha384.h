/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef HMAC_SHA384_H
#define HMAC_SHA384_H
#include "kernel/types.h"
#include "security/crypto/sha512.h"

/* ============================================================
 * hmac_sha384.h -- HMAC (RFC 2104) over SHA-384, the keyed hash
 * TLS 1.2's PRF is built from in the *_SHA384 cipher suites.
 * Same recipe as hmac_sha256.h; only the hash and its block size
 * differ: SHA-384 works on 128-byte blocks (SHA-256 on 64), and
 * HMAC pads/truncates the key to exactly one block.
 * ============================================================ */

#define HMAC_SHA384_BLOCK_SIZE 128

void hmac_sha384(const u8 *key, u32 key_len,
                               const u8 *msg, u32 msg_len,
                               u8 out[48]);

#endif
