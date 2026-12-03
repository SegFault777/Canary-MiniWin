/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef GCM_H
#define GCM_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "security/crypto/aes.h"

typedef unsigned long long u64;

/* ============================================================
 * gcm.h -- AES-GCM, per NIST SP 800-38D. The AEAD (Authenticated
 * Encryption with Associated Data) cipher this client actually needs:
 * discovered during development that the servers/gateways worth
 * talking to on the real internet have largely retired CBC-mode cipher
 * suites (BEAST/Lucky13-era hardening) in favor of AEAD ones, so GCM
 * isn't a nice-to-have alternative to src/security/crypto/aes.h's CBC mode -- for
 * this client's one supported cipher suite
 * (TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256), it's the only mode that
 * matters. GCM also folds authentication into the same pass as
 * encryption (the output IS the auth tag; no separate HMAC step,
 * unlike CBC's MAC-then-encrypt), which is part of why it replaced CBC
 * industry-wide rather than just supplementing it.
 *
 * Two pieces: CTR-mode encryption (built directly on aes.h's block
 * primitive -- encrypt a counter, XOR with plaintext, increment,
 * repeat) and GHASH, a MAC built from multiplication in GF(2^128).
 *
 * pre-21 rewrite: GHASH used to be the spec appendix's bit-serial
 * multiply (128 shift-and-xor steps PER 16-byte block) fed from a
 * 16KB stack scratch buffer. Two problems: a 16KB record cost on the
 * order of a hundred thousand of those steps per block-batch -- painful
 * once pages are 100KB+ -- and the scratch buffer alone was a third of
 * the old stack's entire budget. Now it is the standard 4-bit table
 * method (Shoup): precompute the 16 multiples of H by every 4-bit
 * value once per call, then each block is 32 table lookups. And it
 * streams: AAD, ciphertext and the length block are absorbed
 * piece by piece into a 16-byte accumulator, so nothing needs
 * assembling in a buffer first. It also takes either AES key size
 * (the context knows its own round count).
 * ============================================================ */

#define GCM_BLOCK_SIZE 16
#define GCM_TAG_SIZE   16
#define GCM_IV_SIZE    12   /* TLS's GCM record nonce: a 4-byte fixed
                            * salt (from key derivation) followed by an
                            * 8-byte explicit per-record value -- see
                            * src/net/tls/tls.h for how those two pieces get
                            * assembled into this 12-byte whole */

/* The protocol's own per-record ceiling for what goes through one
 * GCM call: 16384 bytes of plaintext (RFC 5246/8446) plus AEAD
 * expansion. gcm itself no longer needs a buffer this size (it
 * streams) -- the constant remains for tls.h's record sizing. */
#define GCM_MAX_PAYLOAD 16416

static inline void gcm_xor_block(u8 out[16], const u8 a[16], const u8 b[16]) {
    for (int i = 0; i < 16; i++) out[i] = (u8)(a[i] ^ b[i]);
}

/* GF(2^128) multiplication, per SP 800-38D Algorithm 1: processes X's
 * 128 bits MSB-first, conditionally XORing a running copy of Y (which
 * itself gets right-shifted each round, with the reduction polynomial
 * R=0xE1000...0 XORed in whenever a 1 bit would otherwise fall off the
 * bottom). This one function, called once per 16-byte block of
 * associated data and ciphertext, is GHASH's entire mathematical
 * content -- everything else about GHASH is just chaining these
 * multiplies block by block. */
/* ---- GHASH via 4-bit tables -----------------------------------
 * The GHASH key H (= AES_K(0^128)) is a fixed element of GF(2^128).
 * Multiplying an arbitrary block X by H bit-serially is slow; but X
 * can be sliced into 32 nibbles and H*nibble precomputed for all 16
 * nibble values (two u64 halves each => 256 bytes). Then X*H is: walk
 * the nibbles from the last byte to the first, and for each one
 * shift the running result right by 4 bits (folding the 4 bits that
 * fall off back in via the reduction table `last4`) and XOR in the
 * table entry. Bit order note: GCM numbers bits "backwards" (bit 0 is
 * the MOST significant bit of byte 0), which is why the reduction
 * polynomial shows up as 0xE1 in the top byte and shifts go right. */
typedef struct {
    u64 hl[16];   /* low  64 bits of nibble*H */
    u64 hh[16];   /* high 64 bits of nibble*H */
} gcm_table_t;

static inline u64 gcm_get64_be(const u8 *p) {
    return ((u64)p[0] << 56) | ((u64)p[1] << 48) | ((u64)p[2] << 40) | ((u64)p[3] << 32) |
           ((u64)p[4] << 24) | ((u64)p[5] << 16) | ((u64)p[6] << 8)  |  (u64)p[7];
}
static inline void gcm_put64_be(u8 *p, u64 v) {
    for (int i = 0; i < 8; i++) p[i] = (u8)(v >> (56 - 8 * i));
}

/* y = y * H, in place. */
void gcm_mult_h(const gcm_table_t *t, u8 y[16]);

/* The final GHASH block: [len(AAD) in bits]_64 || [len(C) in bits]_64. */
static inline void gcm_absorb_lengths(const gcm_table_t *t, u8 y[16], u32 aad_len, u32 ct_len) {
    u64 aad_bits = (u64)aad_len * 8, ct_bits = (u64)ct_len * 8;
    u8 blk[16];
    gcm_put64_be(blk, aad_bits);
    gcm_put64_be(blk + 8, ct_bits);
    for (int i = 0; i < 16; i++) y[i] ^= blk[i];
    gcm_mult_h(t, y);
}

/* Encrypts `plaintext` (len bytes, in place) and produces the 16-byte
 * authentication tag, per SP 800-38D's algorithm for a 96-bit IV (the
 * only IV length TLS's GCM cipher suites use). `aad` is the additional
 * authenticated data (TLS's record header: sequence number, content
 * type, version, length) -- authenticated but never encrypted. */
void gcm_encrypt(const aes_ctx_t *aes, const u8 iv[GCM_IV_SIZE],
                                const u8 *aad, u32 aad_len,
                                u8 *plaintext, u32 pt_len,
                                u8 tag_out[GCM_TAG_SIZE]);

/* Decrypts `ciphertext` (in place) after independently recomputing the
 * tag to compare against `tag_in`. Returns 1 if the tag matches (data
 * is authentic and now decrypted in place), 0 if it doesn't -- and in
 * that case the ciphertext is left UNTOUCHED (the tag is checked over
 * the ciphertext BEFORE any decryption, so a forged record never even
 * becomes plaintext in the buffer). GCM's whole security argument
 * rests on that check coming first, so src/net/tls/tls.h treats a failed
 * gcm_decrypt() as a corrupted/tampered record: tear the connection
 * down, don't salvage anything. */
int gcm_decrypt(const aes_ctx_t *aes, const u8 iv[GCM_IV_SIZE],
                               const u8 *aad, u32 aad_len,
                               u8 *ciphertext, u32 ct_len,
                               const u8 tag_in[GCM_TAG_SIZE]);

#endif
