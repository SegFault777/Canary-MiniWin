/* SPDX-License-Identifier: GPL-3.0-only */
/* pkcs1.c -- the definitions of security/crypto/pkcs1.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "security/crypto/pkcs1.h"
#include "kernel/types.h"
#include "security/crypto/bignum.h"

/* PKCS#1 v1.5's DigestInfo prefix for SHA-256 -- the DER encoding of
 * SEQUENCE { SEQUENCE { OID sha256, NULL }, OCTET STRING (32 bytes) },
 * everything up through the OCTET STRING's own tag+length. Verified
 * against a real RSA signature produced and "publicly decrypted"
 * during development, not hand-derived from the ASN.1 spec (see
 * src/security/crypto/x509.h's OID comment for the same cross-checking philosophy). */
static const u8 PKCS1_SHA256_DIGESTINFO_PREFIX[] = {
    0x30,0x31,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x01,0x05,0x00,0x04,0x20
};

/* Verifies an RSA-PKCS1v1.5-SHA256 signature over an arbitrary blob of
 * already-hashed... no, over the raw data itself (this function hashes
 * it internally) -- the one signature-checking primitive both
 * src/security/crypto/x509.h (verifying a certificate against its issuer) and
 * src/net/tls/tls.h (verifying a ServerKeyExchange message against the
 * leaf certificate's key) need, factored out here so the actual
 * "unwrap the RSA public-key operation and check the PKCS#1 padding
 * shape" logic exists exactly once. Returns 1 only if every check
 * passes: correct padding shape, correct DigestInfo prefix, and the
 * recovered hash bytes equal SHA-256(data) exactly. */
/* The other two DigestInfo prefixes real certificate chains need. Same
 * shape as the SHA-256 one above: SEQUENCE { SEQUENCE { OID <hash>, NULL },
 * OCTET STRING (<digest length> bytes) } -- only the OID's last byte
 * (…04 02 02 = sha384, …04 02 03 = sha512) and the lengths change. Checked
 * against real signatures (the host test in tools/test/), not derived by hand. */
static const u8 PKCS1_SHA384_DIGESTINFO_PREFIX[] = {
    0x30,0x41,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x02,0x05,0x00,0x04,0x30
};

static const u8 PKCS1_SHA512_DIGESTINFO_PREFIX[] = {
    0x30,0x51,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x03,0x05,0x00,0x04,0x40
};

/* Verifies an RSASSA-PKCS1-v1_5 signature over `data`, hashing it with
 * `hash_id` -- the one signature-checking primitive both src/security/crypto/x509.h
 * (a certificate against its issuer) and src/net/tls/tls.h (a ServerKeyExchange
 * against the leaf's key) need, so the "undo the RSA public-key operation
 * and check the padding shape" logic exists exactly once. Returns 1 only if
 * every check passes: correct padding shape, the DigestInfo prefix for this
 * hash, and recovered digest bytes exactly equal to hash(data). */
int pkcs1_verify(int hash_id, const u8 *data, u32 data_len,
                               const u8 *sig, u32 sig_len,
                               const bignum_t *modulus, u32 exponent) {
    const u8 *prefix; u32 prefix_len;
    if (hash_id == PKCS1_HASH_SHA256)      { prefix = PKCS1_SHA256_DIGESTINFO_PREFIX; prefix_len = (u32)sizeof(PKCS1_SHA256_DIGESTINFO_PREFIX); }
    else if (hash_id == PKCS1_HASH_SHA384) { prefix = PKCS1_SHA384_DIGESTINFO_PREFIX; prefix_len = (u32)sizeof(PKCS1_SHA384_DIGESTINFO_PREFIX); }
    else if (hash_id == PKCS1_HASH_SHA512) { prefix = PKCS1_SHA512_DIGESTINFO_PREFIX; prefix_len = (u32)sizeof(PKCS1_SHA512_DIGESTINFO_PREFIX); }
    else return 0;

    u32 mod_bytes;
    { int bits = bn_bit_length(modulus); mod_bytes = (u32)((bits + 7) / 8); }
    if (mod_bytes == 0 || mod_bytes > 512) return 0;
    if (sig_len != mod_bytes) return 0;

    bignum_t sig_bn, recovered_bn;
    bn_from_bytes_be(&sig_bn, sig, sig_len);
    bn_modpow_u32exp(&recovered_bn, &sig_bn, exponent, modulus);

    u8 recovered[512];
    bn_to_bytes_be(&recovered_bn, recovered, mod_bytes);

    if (mod_bytes < 11) return 0;
    if (recovered[0] != 0x00 || recovered[1] != 0x01) return 0;
    u32 i = 2;
    while (i < mod_bytes && recovered[i] == 0xFF) i++;
    if (i < 10) return 0;
    if (i >= mod_bytes || recovered[i] != 0x00) return 0;
    i++;

    u8 expected_hash[64];
    u32 hash_len = pkcs1_hash(hash_id, data, data_len, expected_hash);
    u32 digestinfo_len = mod_bytes - i;
    if (digestinfo_len != prefix_len + hash_len) return 0;
    for (u32 j = 0; j < prefix_len; j++) {
        if (recovered[i + j] != prefix[j]) return 0;
    }
    for (u32 j = 0; j < hash_len; j++) {
        if (recovered[i + prefix_len + j] != expected_hash[j]) return 0;
    }
    return 1;
}

/* Verifies an RSASSA-PSS signature (RFC 8017 8.1.2 / 9.1.2) with MGF1 over the same hash and a salt as long as the hash -- the only
 * parameters TLS 1.3 (rsa_pss_rsae_sha256/384/512) and TLS 1.2's rsa_pss_rsae_* allow. Returns 1 only if the recovered encoded message
 * has the 0xBC trailer, a zero-padded DB ending in 0x01 + salt, clear top bits, and hashes back to the same H. */
int pkcs1_pss_verify(int hash_id, const u8 *data, u32 data_len, const u8 *sig, u32 sig_len,
                                   const bignum_t *modulus, u32 exponent) {
    u32 hlen = hash_id == PKCS1_HASH_SHA256 ? 32u : hash_id == PKCS1_HASH_SHA384 ? 48u : hash_id == PKCS1_HASH_SHA512 ? 64u : 0u;
    if (!hlen) return 0;
    int bits = bn_bit_length(modulus);
    u32 k = (u32)((bits + 7) / 8);
    if (k < hlen * 2 + 2 || k > 512 || sig_len != k) return 0;
    bignum_t sig_bn, rec_bn;
    bn_from_bytes_be(&sig_bn, sig, sig_len);
    bn_modpow_u32exp(&rec_bn, &sig_bn, exponent, modulus);
    u8 full[512];
    bn_to_bytes_be(&rec_bn, full, k);
    u32 em_bits = (u32)bits - 1, em_len = (em_bits + 7) / 8;
    const u8 *em = full;
    if (em_len < k) { if (full[0] != 0) return 0; em = full + 1; }           /* modulus with bit length = 1 mod 8: one leading byte is always zero */
    if (em_len < hlen + hlen + 2 || em[em_len - 1] != 0xBC) return 0;
    u32 db_len = em_len - hlen - 1;
    const u8 *masked = em, *h = em + db_len;
    u32 top = 8 * em_len - em_bits;                                          /* bits of the first byte that must be zero */
    if (top && (masked[0] >> (8 - top)) != 0) return 0;
    u8 db[512];
    for (u32 i = 0; i < db_len; i++) db[i] = masked[i];
    for (u32 c = 0, off = 0; off < db_len; c++) {                            /* DB = maskedDB xor MGF1(H, db_len) */
        u8 buf[64 + 4], d[64];
        for (u32 i = 0; i < hlen; i++) buf[i] = h[i];
        buf[hlen] = (u8)(c >> 24); buf[hlen + 1] = (u8)(c >> 16); buf[hlen + 2] = (u8)(c >> 8); buf[hlen + 3] = (u8)c;
        pkcs1_hash(hash_id, buf, hlen + 4, d);
        for (u32 i = 0; i < hlen && off < db_len; i++, off++) db[off] ^= d[i];
    }
    if (top) db[0] &= (u8)(0xFFu >> top);
    u32 zeros = db_len - hlen - 1;                                           /* DB = 00..00 || 01 || salt(hlen) */
    for (u32 i = 0; i < zeros; i++) if (db[i] != 0) return 0;
    if (db[zeros] != 0x01) return 0;
    u8 mp[8 + 64 + 64], mh[64];
    pkcs1_hash(hash_id, data, data_len, mh);
    for (u32 i = 0; i < 8; i++) mp[i] = 0;
    for (u32 i = 0; i < hlen; i++) mp[8 + i] = mh[i];
    for (u32 i = 0; i < hlen; i++) mp[8 + hlen + i] = db[zeros + 1 + i];
    u8 hp[64];
    pkcs1_hash(hash_id, mp, 8 + hlen + hlen, hp);
    u8 diff = 0;
    for (u32 i = 0; i < hlen; i++) diff |= (u8)(hp[i] ^ h[i]);
    return diff == 0;
}

static inline int pkcs1_encrypt(const u8 *secret, u32 secret_len,
                                  u32 modulus_len,
                                  const bignum_t *modulus, u32 exponent,
                                  pkcs1_rand_byte_fn rand_byte,
                                  u8 *out) {
    if (modulus_len < 11 || secret_len > modulus_len - 11) return 0;
    if (modulus_len > 512) return 0; /* matches x509.h's signature buffer
                                      * cap -- nothing bigger than
                                      * RSA-4096 is supported anywhere
                                      * in this client */

    u8 block[512];
    u32 pad_len = modulus_len - secret_len - 3;

    block[0] = 0x00;
    block[1] = 0x02;
    for (u32 i = 0; i < pad_len; i++) {
        u8 b;
        do { b = rand_byte(); } while (b == 0x00); /* padding bytes must be non-zero --
                                                     * a zero byte here would look like
                                                     * the block's own 0x00 separator */
        block[2 + i] = b;
    }
    block[2 + pad_len] = 0x00;
    for (u32 i = 0; i < secret_len; i++) block[3 + pad_len + i] = secret[i];

    bignum_t block_bn, result_bn;
    bn_from_bytes_be(&block_bn, block, modulus_len);
    bn_modpow_u32exp(&result_bn, &block_bn, exponent, modulus);
    bn_to_bytes_be(&result_bn, out, modulus_len);
    return 1;
}

