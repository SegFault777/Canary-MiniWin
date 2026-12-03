/* SPDX-License-Identifier: GPL-3.0-only */
/* gcm.c -- the definitions of security/crypto/gcm.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "security/crypto/gcm.h"
#include "kernel/types.h"
#include "security/crypto/aes.h"

static inline void gcm_build_table(gcm_table_t *t, const u8 h[16]) {
    u64 vh = gcm_get64_be(h);
    u64 vl = gcm_get64_be(h + 8);

    t->hl[0] = 0; t->hh[0] = 0;
    t->hl[8] = vl; t->hh[8] = vh;          /* index 8 = the single bit "1000" = H itself */
    for (int i = 4; i > 0; i >>= 1) {      /* 4, 2, 1 = H shifted right (i.e. multiplied by x) once each */
        u64 carry = (vl & 1) ? 0xe100000000000000ULL : 0;
        vl = (vh << 63) | (vl >> 1);
        vh = (vh >> 1) ^ carry;
        t->hl[i] = vl; t->hh[i] = vh;
    }
    for (int i = 2; i < 16; i <<= 1) {     /* every other entry is an XOR of power-of-two entries */
        for (int j = 1; j < i; j++) {
            t->hh[i + j] = t->hh[i] ^ t->hh[j];
            t->hl[i + j] = t->hl[i] ^ t->hl[j];
        }
    }
}

/* y = y * H, in place. */
void gcm_mult_h(const gcm_table_t *t, u8 y[16]) {
    static const u64 last4[16] = {
        0x0000, 0x1c20, 0x3840, 0x2460, 0x7080, 0x6ca0, 0x48c0, 0x54e0,
        0xe100, 0xfd20, 0xd940, 0xc560, 0x9180, 0x8da0, 0xa9c0, 0xb5e0 };
    u32 lo = y[15] & 0xf;
    u64 zh = t->hh[lo], zl = t->hl[lo];
    for (int i = 15; i >= 0; i--) {
        lo = y[i] & 0xf;
        u32 hi = (y[i] >> 4) & 0xf;
        if (i != 15) {
            u32 rem = (u32)(zl & 0xf);
            zl = (zh << 60) | (zl >> 4);
            zh = zh >> 4;
            zh ^= last4[rem] << 48;
            zh ^= t->hh[lo];
            zl ^= t->hl[lo];
        }
        u32 rem = (u32)(zl & 0xf);
        zl = (zh << 60) | (zl >> 4);
        zh = zh >> 4;
        zh ^= last4[rem] << 48;
        zh ^= t->hh[hi];
        zl ^= t->hl[hi];
    }
    gcm_put64_be(y, zh);
    gcm_put64_be(y + 8, zl);
}

/* Folds `len` bytes into the GHASH accumulator y, zero-padding the
 * final partial block (which is exactly what GCM specifies for AAD and
 * ciphertext each: pad each to a 16-byte boundary independently). */
static inline void gcm_absorb(const gcm_table_t *t, u8 y[16], const u8 *data, u32 len) {
    while (len >= 16) {
        for (int i = 0; i < 16; i++) y[i] ^= data[i];
        gcm_mult_h(t, y);
        data += 16; len -= 16;
    }
    if (len > 0) {
        for (u32 i = 0; i < len; i++) y[i] ^= data[i];   /* the rest of the block is an implicit 0-pad */
        gcm_mult_h(t, y);
    }
}

static inline void gcm_inc32(u8 counter[16]) {
    /* increments only the last 4 bytes, wrapping within them -- per
     * spec, GCM's counter deliberately does NOT carry into the fixed
     * nonce portion of the block even on overflow (not a concern here:
     * no single TLS record this client ever sends or receives is
     * remotely close to 2^32 blocks) */
    for (int i = 15; i >= 12; i--) {
        counter[i]++;
        if (counter[i] != 0) break;
    }
}

/* CTR-mode keystream generation/application: XORs `data` in place with
 * successive AES_encrypt(counter) blocks, incrementing counter (via
 * gcm_inc32) between blocks. Identical operation for encrypt and
 * decrypt -- CTR mode's defining, convenient property. */
static inline void gcm_ctr_apply(const aes_ctx_t *aes, u8 counter[16], u8 *data, u32 len) {
    u8 keystream[16];
    u32 off = 0;
    while (off < len) {
        for (int i = 0; i < 16; i++) keystream[i] = counter[i];
        aes128_encrypt_block(aes, keystream);
        u32 chunk = (len - off < 16) ? (len - off) : 16;
        for (u32 i = 0; i < chunk; i++) data[off + i] = (u8)(data[off + i] ^ keystream[i]);
        gcm_inc32(counter);
        off += chunk;
    }
}

/* Computes the GCM tag over (aad, ciphertext) for a 96-bit IV:
 *   tag = GHASH_H(aad, ciphertext, lengths) XOR AES_K(J0),  J0 = IV || 0x00000001 */
static inline void gcm_compute_tag(const aes_ctx_t *aes, const u8 iv[GCM_IV_SIZE],
                                   const u8 *aad, u32 aad_len,
                                   const u8 *ct, u32 ct_len,
                                   u8 tag_out[GCM_TAG_SIZE]) {
    u8 h[16] = {0};
    aes128_encrypt_block(aes, h);           /* H = E(K, 0^128) */

    gcm_table_t table;
    gcm_build_table(&table, h);

    u8 y[16] = {0};
    gcm_absorb(&table, y, aad, aad_len);
    gcm_absorb(&table, y, ct, ct_len);
    gcm_absorb_lengths(&table, y, aad_len, ct_len);

    u8 j0[16];
    for (int i = 0; i < 12; i++) j0[i] = iv[i];
    j0[12] = 0; j0[13] = 0; j0[14] = 0; j0[15] = 1;
    aes128_encrypt_block(aes, j0);          /* E(K, J0) */
    gcm_xor_block(tag_out, y, j0);
}

/* Encrypts `plaintext` (len bytes, in place) and produces the 16-byte
 * authentication tag, per SP 800-38D's algorithm for a 96-bit IV (the
 * only IV length TLS's GCM cipher suites use). `aad` is the additional
 * authenticated data (TLS's record header: sequence number, content
 * type, version, length) -- authenticated but never encrypted. */
void gcm_encrypt(const aes_ctx_t *aes, const u8 iv[GCM_IV_SIZE],
                                const u8 *aad, u32 aad_len,
                                u8 *plaintext, u32 pt_len,
                                u8 tag_out[GCM_TAG_SIZE]) {
    u8 counter[16];
    for (int i = 0; i < 12; i++) counter[i] = iv[i];
    counter[12] = 0; counter[13] = 0; counter[14] = 0; counter[15] = 1;
    gcm_inc32(counter);                                   /* first data counter is J0+1 */
    gcm_ctr_apply(aes, counter, plaintext, pt_len);       /* plaintext -> ciphertext, in place */
    gcm_compute_tag(aes, iv, aad, aad_len, plaintext, pt_len, tag_out);
}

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
                               const u8 tag_in[GCM_TAG_SIZE]) {
    u8 expected[16];
    gcm_compute_tag(aes, iv, aad, aad_len, ciphertext, ct_len, expected);

    u8 diff = 0;
    for (int i = 0; i < 16; i++) diff |= (u8)(expected[i] ^ tag_in[i]);
    if (diff != 0) return 0;

    u8 counter[16];
    for (int i = 0; i < 12; i++) counter[i] = iv[i];
    counter[12] = 0; counter[13] = 0; counter[14] = 0; counter[15] = 1;
    gcm_inc32(counter);
    gcm_ctr_apply(aes, counter, ciphertext, ct_len);
    return 1;
}

