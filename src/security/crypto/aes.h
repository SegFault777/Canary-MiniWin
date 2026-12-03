/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef AES_H
#define AES_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"

/* ============================================================
 * aes.h -- AES-128 and AES-256, per FIPS-197 (no AES-192: nothing in
 * TLS asks for it). The original client only ever needed the 128-bit
 * key -- one cipher suite, one key size. The *_AES_256_GCM_SHA384 suites
 * (0xC02C/0xC030) that a lot of real servers prefer need the 256-bit
 * variant, whose only differences are 14 rounds instead of 10 and a
 * slightly fussier key schedule.
 *
 * A straightforward, table-based implementation: the classic S-box and
 * its inverse as literal 256-byte lookup tables (the "byte substitution
 * that took cryptographers a while to justify mathematically" -- see
 * any AES writeup for the actual GF(2^8) derivation; this file just
 * uses the resulting numbers, same as every AES implementation not
 * trying to also be a side-channel-hardened bitsliced masterpiece).
 * No AES-NI, no constant-time guarantees -- this is correctness-first,
 * matching this kernel's general stance that the CPU it runs on
 * (whatever QEMU or real hardware presents) is not assumed to have any
 * particular instruction set extension.
 * ============================================================ */

extern const u8 aes_sbox[256];

extern const u8 aes_inv_sbox[256];

/* One context type for both key sizes. AES-128 runs 10 rounds and needs
 * 11 round keys; AES-256 runs 14 rounds and needs 15. Sizing for the big
 * one and remembering the round count costs the 128-bit path 64 spare
 * bytes and nothing else. (The name aes128_ctx_t stays as an alias
 * because half the kernel already spells it that way -- renaming it
 * would touch files that have no business changing.) */
typedef struct {
    u8 round_key[15][16];
    int rounds;             /* 10 for AES-128, 14 for AES-256 */
} aes_ctx_t;
typedef aes_ctx_t aes128_ctx_t;

/* GF(2^8) multiplication by 2, reduced modulo the AES polynomial
 * (x^8+x^4+x^3+x+1, i.e. 0x11b) -- the one piece of finite-field
 * arithmetic AES's MixColumns step needs. Every other multiplication
 * MixColumns uses (by 1 or by 3) is built from this via xor/shift, so
 * this one function is the entire "Galois field math" this file needs. */
static inline u8 aes_xtime(u8 x) {
    u8 hi = (u8)(x & 0x80);
    u8 shifted = (u8)(x << 1);
    return hi ? (u8)(shifted ^ 0x1b) : shifted;
}
static inline u8 aes_mul(u8 a, u8 b) {
    u8 result = 0;
    for (int i = 0; i < 8; i++) {
        if (b & 1) result = (u8)(result ^ a);
        a = aes_xtime(a);
        b = (u8)(b >> 1);
    }
    return result;
}

/* Expands a key (16 or 32 bytes) into round keys. Standard Rijndael key
 * schedule: each new 4-byte word is the word Nk positions back XORed
 * with the previous word, where every Nk-th word first goes through
 * RotWord+SubWord+Rcon. AES-256 adds one twist the 128-bit schedule
 * doesn't have: halfway through each 8-word group (i % 8 == 4) the
 * previous word gets a bare SubWord, no rotation, no Rcon. */
void aes_set_key(aes_ctx_t *ctx, const u8 *key, int key_len);
static inline void aes128_set_key(aes_ctx_t *ctx, const u8 key[16]) { aes_set_key(ctx, key, 16); }
static inline void aes256_set_key(aes_ctx_t *ctx, const u8 key[32]) { aes_set_key(ctx, key, 32); }

static inline void aes_add_round_key(u8 state[16], const u8 rk[16]) {
    for (int i = 0; i < 16; i++) state[i] = (u8)(state[i] ^ rk[i]);
}
static inline void aes_sub_bytes(u8 state[16]) {
    for (int i = 0; i < 16; i++) state[i] = aes_sbox[state[i]];
}
static inline void aes_inv_sub_bytes(u8 state[16]) {
    for (int i = 0; i < 16; i++) state[i] = aes_inv_sbox[state[i]];
}

/* State is stored column-major (state[col*4+row]), matching the spec's
 * own 4x4 byte-matrix layout when the 16 input bytes are read in order. */
static inline void aes_shift_rows(u8 s[16]) {
    u8 t;
    /* row 1: shift left by 1 */
    t = s[1]; s[1] = s[5]; s[5] = s[9]; s[9] = s[13]; s[13] = t;
    /* row 2: shift left by 2 */
    t = s[2]; s[2] = s[10]; s[10] = t;
    t = s[6]; s[6] = s[14]; s[14] = t;
    /* row 3: shift left by 3 (== shift right by 1) */
    t = s[15]; s[15] = s[11]; s[11] = s[7]; s[7] = s[3]; s[3] = t;
}
static inline void aes_inv_shift_rows(u8 s[16]) {
    u8 t;
    t = s[13]; s[13] = s[9]; s[9] = s[5]; s[5] = s[1]; s[1] = t;
    t = s[2]; s[2] = s[10]; s[10] = t;
    t = s[6]; s[6] = s[14]; s[14] = t;
    t = s[3]; s[3] = s[7]; s[7] = s[11]; s[11] = s[15]; s[15] = t;
}

static inline void aes_mix_columns(u8 s[16]) {
    for (int c = 0; c < 4; c++) {
        u8 *col = s + c * 4;
        u8 a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
        col[0] = (u8)(aes_mul(a0,2) ^ aes_mul(a1,3) ^ a2 ^ a3);
        col[1] = (u8)(a0 ^ aes_mul(a1,2) ^ aes_mul(a2,3) ^ a3);
        col[2] = (u8)(a0 ^ a1 ^ aes_mul(a2,2) ^ aes_mul(a3,3));
        col[3] = (u8)(aes_mul(a0,3) ^ a1 ^ a2 ^ aes_mul(a3,2));
    }
}
static inline void aes_inv_mix_columns(u8 s[16]) {
    for (int c = 0; c < 4; c++) {
        u8 *col = s + c * 4;
        u8 a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
        col[0] = (u8)(aes_mul(a0,14) ^ aes_mul(a1,11) ^ aes_mul(a2,13) ^ aes_mul(a3,9));
        col[1] = (u8)(aes_mul(a0,9) ^ aes_mul(a1,14) ^ aes_mul(a2,11) ^ aes_mul(a3,13));
        col[2] = (u8)(aes_mul(a0,13) ^ aes_mul(a1,9) ^ aes_mul(a2,14) ^ aes_mul(a3,11));
        col[3] = (u8)(aes_mul(a0,11) ^ aes_mul(a1,13) ^ aes_mul(a2,9) ^ aes_mul(a3,14));
    }
}

/* Encrypts exactly one 16-byte block in place. The textbook AES round
 * structure: an initial key whitening, 9 full rounds, then a final
 * round that skips MixColumns (per spec -- the last round is always
 * shaped slightly differently). */
void aes128_encrypt_block(const aes_ctx_t *ctx, u8 block[16]);

void aes128_decrypt_block(const aes_ctx_t *ctx, u8 block[16]);

/* CBC mode: each block is XORed with the previous ciphertext block (or
 * the IV, for the first one) before encrypting -- the standard way to
 * turn a block cipher into something that doesn't leak "these two
 * plaintext blocks were identical" the way naive ECB does. `len` must
 * be a multiple of 16; the caller (src/net/tls/tls.h) is responsible for
 * PKCS#7 padding before calling this, same division of labor as any
 * CBC-mode library. Operates in place; `iv` is consumed (read) but not
 * modified -- pass a copy if the caller still needs the original IV
 * afterward. */
static inline void aes128_cbc_encrypt(const aes128_ctx_t *ctx, const u8 iv[16], u8 *data, u32 len) {
    u8 prev[16];
    for (int i = 0; i < 16; i++) prev[i] = iv[i];
    for (u32 off = 0; off < len; off += 16) {
        for (int i = 0; i < 16; i++) data[off + i] = (u8)(data[off + i] ^ prev[i]);
        aes128_encrypt_block(ctx, data + off);
        for (int i = 0; i < 16; i++) prev[i] = data[off + i];
    }
}
static inline void aes128_cbc_decrypt(const aes128_ctx_t *ctx, const u8 iv[16], u8 *data, u32 len) {
    u8 prev[16], cur_ct[16];
    for (int i = 0; i < 16; i++) prev[i] = iv[i];
    for (u32 off = 0; off < len; off += 16) {
        for (int i = 0; i < 16; i++) cur_ct[i] = data[off + i]; /* save before decrypting in place */
        aes128_decrypt_block(ctx, data + off);
        for (int i = 0; i < 16; i++) data[off + i] = (u8)(data[off + i] ^ prev[i]);
        for (int i = 0; i < 16; i++) prev[i] = cur_ct[i];
    }
}

#endif
