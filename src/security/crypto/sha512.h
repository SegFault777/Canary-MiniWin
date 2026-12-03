/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef SHA512_H
#define SHA512_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"

typedef unsigned long long u64; /* same redundant-but-legal typedef as sha256.h and friends */

/* ============================================================
 * sha512.h -- SHA-512 and SHA-384, per FIPS 180-4. SHA-384 is not a
 * different algorithm: it is SHA-512 with different starting values
 * (the IVs come from the square roots of the 9th-16th primes instead
 * of the 1st-8th) whose 64-byte output is simply cut off at 48 bytes.
 * So one core, two front doors.
 *
 * WHY THIS FILE EXISTS: TLS_ECDHE_*_WITH_AES_256_GCM_SHA384 (cipher
 * suites 0xC02C / 0xC030) runs its PRF and Finished hash through
 * SHA-384, and a large share of real certificate chains are signed
 * with sha384WithRSAEncryption / ecdsa-with-SHA384 (Sectigo's RSA
 * intermediates, every P-384 CA). The old client spoke SHA-256 only
 * and so failed on both -- with an "untrusted certificate" that was
 * really "I can't do the maths you used."
 *
 * Constraint reminder: no libgcc here, so no 64-bit division or
 * modulo. SHA-512 needs neither -- only add, rotate, shift, xor, and,
 * which the compiler expands into 32-bit pairs on its own.
 * ============================================================ */

#define SHA512_BLOCK_SIZE  128
#define SHA512_DIGEST_SIZE 64
#define SHA384_DIGEST_SIZE 48

typedef struct {
    u64 state[8];
    u8  block[SHA512_BLOCK_SIZE];
    u32 block_len;      /* bytes currently buffered in block[] */
    u64 total_len;      /* message length in BYTES so far (a 2^64-byte
                         * message is not a scenario this kernel has to
                         * survive, so the spec's 128-bit length field
                         * is filled from this one 64-bit counter) */
} sha512_ctx_t;

static inline u64 sha512_rotr(u64 x, int n) { return (x >> n) | (x << (64 - n)); }

static inline u64 sha512_get64_be(const u8 *p) {
    return ((u64)p[0] << 56) | ((u64)p[1] << 48) | ((u64)p[2] << 40) | ((u64)p[3] << 32) |
           ((u64)p[4] << 24) | ((u64)p[5] << 16) | ((u64)p[6] << 8)  |  (u64)p[7];
}
static inline void sha512_put64_be(u8 *p, u64 v) {
    for (int i = 0; i < 8; i++) p[i] = (u8)(v >> (56 - 8 * i));
}

static inline void sha512_init(sha512_ctx_t *ctx) {
    static const u64 iv[8] = {
        0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL };
    for (int i = 0; i < 8; i++) ctx->state[i] = iv[i];
    ctx->block_len = 0;
    ctx->total_len = 0;
}

/* SHA-384 = the same engine from a different starting point. */
static inline void sha384_init(sha512_ctx_t *ctx) {
    static const u64 iv[8] = {
        0xcbbb9d5dc1059ed8ULL,0x629a292a367cd507ULL,0x9159015a3070dd17ULL,0x152fecd8f70e5939ULL,
        0x67332667ffc00b31ULL,0x8eb44a8768581511ULL,0xdb0c2e0d64f98fa7ULL,0x47b5481dbefa4fa4ULL };
    for (int i = 0; i < 8; i++) ctx->state[i] = iv[i];
    ctx->block_len = 0;
    ctx->total_len = 0;
}

void sha512_update(sha512_ctx_t *ctx, const u8 *data, u32 len);

/* Pads (0x80, zeros, 128-bit big-endian bit length), runs the last
 * block(s), and writes the first `out_len` bytes of the state (64 for
 * SHA-512, 48 for SHA-384). The ctx is spent afterwards. */
void sha512_final_n(sha512_ctx_t *ctx, u8 *out, u32 out_len);
static inline void sha512_final(sha512_ctx_t *ctx, u8 out[64]) { sha512_final_n(ctx, out, 64); }
static inline void sha384_final(sha512_ctx_t *ctx, u8 out[48]) { sha512_final_n(ctx, out, 48); }

static inline void sha512(const u8 *data, u32 len, u8 out[64]) {
    sha512_ctx_t c; sha512_init(&c); sha512_update(&c, data, len); sha512_final(&c, out);
}
static inline void sha384(const u8 *data, u32 len, u8 out[48]) {
    sha512_ctx_t c; sha384_init(&c); sha512_update(&c, data, len); sha384_final(&c, out);
}

#endif
