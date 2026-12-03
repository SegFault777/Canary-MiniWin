/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHA256_H
#define SHA256_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"

typedef unsigned long long u64; /* io.h doesn't define this; net.h does
                                 * too, identically -- a duplicate exact
                                 * typedef is legal C, so this header
                                 * works whether or not net.h is also
                                 * included in the same translation unit. */

/* ============================================================
 * sha256.h -- SHA-256, straight from FIPS 180-4, no shortcuts. This is
 * the one hash function everything above it (HMAC, the TLS PRF, RSA
 * signature verification) leans on, so it earns the extra care: every
 * constant below is the literal spec constant, not a "close enough"
 * approximation, and the whole thing is checked against the standard's
 * own test vectors before anything gets to build on top of it.
 * ============================================================ */

typedef struct {
    u32 h[8];
    u8  buf[64];
    u32 buf_len;
    u64 total_len;   /* total message length in BYTES, tracked so the
                      * final length field (in bits) can be written
                      * without needing to know the total up front --
                      * SHA-256 is a streaming hash, fed a chunk at a
                      * time via sha256_update(). */
} sha256_ctx_t;

static inline u32 sha256_rotr(u32 x, int n) { return (x >> n) | (x << (32 - n)); }
static inline u32 sha256_get32_be(const u8 *p) {
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}
static inline void sha256_put32_be(u8 *p, u32 v) {
    p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v;
}

static inline void sha256_init(sha256_ctx_t *ctx) {
    /* the fractional parts of the square roots of the first 8 primes --
     * SHA-256's initial hash value, per spec, not a guess */
    ctx->h[0] = 0x6a09e667; ctx->h[1] = 0xbb67ae85;
    ctx->h[2] = 0x3c6ef372; ctx->h[3] = 0xa54ff53a;
    ctx->h[4] = 0x510e527f; ctx->h[5] = 0x9b05688c;
    ctx->h[6] = 0x1f83d9ab; ctx->h[7] = 0x5be0cd19;
    ctx->buf_len = 0;
    ctx->total_len = 0;
}

void sha256_update(sha256_ctx_t *ctx, const u8 *data, u32 len);

/* Finalizes the hash: appends the mandatory 0x80 byte, zero-pads out to
 * a 56-byte boundary (leaving exactly 8 bytes for the length), writes
 * the total bit-length as a big-endian 64-bit integer, processes
 * whatever block(s) that produced, and serializes h[] as the 32-byte
 * digest. Does not modify ctx for further updates -- this is a
 * one-shot "I'm done" operation, matching how every caller in this
 * codebase actually uses it (hash the whole thing, get the digest,
 * move on). */
void sha256_final(sha256_ctx_t *ctx, u8 out[32]);

/* One-shot convenience wrapper -- init + update + final in one call,
 * for the common case of hashing a single contiguous buffer. */
static inline void sha256(const u8 *data, u32 len, u8 out[32]) {
    sha256_ctx_t ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, data, len);
    sha256_final(&ctx, out);
}

#endif
