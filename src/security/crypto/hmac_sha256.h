/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef HMAC_SHA256_H
#define HMAC_SHA256_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "security/crypto/sha256.h"

/* ============================================================
 * hmac_sha256.h -- HMAC, per RFC 2104: hash(key XOR opad || hash(key
 * XOR ipad || message)). Used two ways further up this stack: as the
 * record-authentication MAC in TLS 1.2's CBC cipher suites, and as the
 * building block of the TLS PRF that derives every session key from
 * the premaster secret. Same "no shortcuts" policy as sha256.h --
 * checked against RFC 4231's own test vectors before anything above it
 * trusts it.
 * ============================================================ */

#define HMAC_SHA256_BLOCK_SIZE 64   /* SHA-256's own block size --
                                     * HMAC pads/truncates the key to
                                     * exactly this length */

void hmac_sha256(const u8 *key, u32 key_len,
                                const u8 *msg, u32 msg_len,
                                u8 out[32]);

#endif
