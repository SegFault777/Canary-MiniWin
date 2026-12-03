/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef PKCS1_H
#define PKCS1_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "security/crypto/bignum.h"
#include "security/crypto/sha256.h"
#include "security/crypto/sha512.h"

/* ============================================================
 * pkcs1.h -- the OTHER direction of PKCS#1 v1.5: padding a short
 * secret up to the RSA modulus's exact byte width before encrypting it
 * with the server's PUBLIC key, for ClientKeyExchange. (x509.h handles
 * the direction this file doesn't: unpadding a signature after the
 * public-key operation reveals it.)
 *
 * The padding shape for encryption is 0x00 0x02 <nonzero random pad
 * bytes, at least 8> 0x00 <the actual secret> -- superficially similar
 * to the 0x00 0x01 0xFF...0xFF 0x00 shape used for signatures, but
 * deliberately different (the 0x02 block type, and *random* nonzero
 * padding instead of a fixed 0xFF run) since encryption padding and
 * signature padding serve different purposes and RFC 2313 gives them
 * different block types precisely so the two are never confusable.
 * ============================================================ */

/* Pads `secret` (secret_len bytes) into a PKCS#1 v1.5 EME-PKCS1-v1_5
 * encryption block exactly `modulus_len` bytes wide, then RSA-encrypts
 * it (raw public-key operation: block^exponent mod modulus) and writes
 * the result -- also exactly modulus_len bytes -- to `out`. Returns 1
 * on success, 0 if secret_len leaves no room for the mandatory padding
 * (needs at least 11 bytes of overhead: 0x00 0x02, 8+ pad bytes, 0x00).
 *
 * `rand_byte` is a caller-supplied source of non-zero random bytes for
 * the padding -- passed as a function pointer rather than this file
 * reaching for its own randomness source, since "where do random bytes
 * come from" is an environment-specific question (src/net/tls/tls.h answers
 * it using whatever this kernel's entropy sources are) that a generic
 * padding routine has no business deciding on its own. */
typedef u8 (*pkcs1_rand_byte_fn)(void);

/* Which hash a signature was made with. Shared by x509.h (a certificate's
 * signatureAlgorithm) and tls.h (a ServerKeyExchange's SignatureAndHashAlgorithm). */
#define PKCS1_HASH_NONE   0
#define PKCS1_HASH_SHA256 1
#define PKCS1_HASH_SHA384 2
#define PKCS1_HASH_SHA512 3

/* Hashes `data` with the named algorithm into `out` (up to 64 bytes) and returns the digest
 * length, or 0 for an unknown algorithm. */
static inline u32 pkcs1_hash(int hash_id, const u8 *data, u32 data_len, u8 out[64]) {
    if (hash_id == PKCS1_HASH_SHA256) { sha256(data, data_len, out); return 32; }
    if (hash_id == PKCS1_HASH_SHA384) { sha384(data, data_len, out); return 48; }
    if (hash_id == PKCS1_HASH_SHA512) { sha512(data, data_len, out); return 64; }
    return 0;
}

/* Verifies an RSASSA-PKCS1-v1_5 signature over `data`, hashing it with
 * `hash_id` -- the one signature-checking primitive both src/security/crypto/x509.h
 * (a certificate against its issuer) and src/net/tls/tls.h (a ServerKeyExchange
 * against the leaf's key) need, so the "undo the RSA public-key operation
 * and check the padding shape" logic exists exactly once. Returns 1 only if
 * every check passes: correct padding shape, the DigestInfo prefix for this
 * hash, and recovered digest bytes exactly equal to hash(data). */
int pkcs1_verify(int hash_id, const u8 *data, u32 data_len,
                               const u8 *sig, u32 sig_len,
                               const bignum_t *modulus, u32 exponent);

/* Verifies an RSASSA-PSS signature (RFC 8017 8.1.2 / 9.1.2) with MGF1 over the same hash and a salt as long as the hash -- the only
 * parameters TLS 1.3 (rsa_pss_rsae_sha256/384/512) and TLS 1.2's rsa_pss_rsae_* allow. Returns 1 only if the recovered encoded message
 * has the 0xBC trailer, a zero-padded DB ending in 0x01 + salt, clear top bits, and hashes back to the same H. */
int pkcs1_pss_verify(int hash_id, const u8 *data, u32 data_len, const u8 *sig, u32 sig_len,
                                   const bignum_t *modulus, u32 exponent);

/* The original SHA-256-only entry point, kept so existing callers read the same. */
static inline int pkcs1_verify_sha256(const u8 *data, u32 data_len,
                                        const u8 *sig, u32 sig_len,
                                        const bignum_t *modulus, u32 exponent) {
    return pkcs1_verify(PKCS1_HASH_SHA256, data, data_len, sig, sig_len, modulus, exponent);
}

#endif
