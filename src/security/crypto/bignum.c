/* SPDX-License-Identifier: GPL-3.0-only */
/* bignum.c -- the definitions of security/crypto/bignum.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "security/crypto/bignum.h"
#include "kernel/types.h"

/* Loads a big-endian byte buffer (the natural wire/DER format for RSA
 * moduli and signatures) into a bignum. `len` bytes, most significant
 * byte first -- exactly how ASN.1 INTEGER and TLS's opaque<> byte
 * vectors both represent big numbers. */
void bn_from_bytes_be(bignum_t *a, const u8 *data, u32 len) {
    bn_zero(a);
    for (u32 i = 0; i < len; i++) {
        u32 byte_index = len - 1 - i; /* position from the start of data */
        u32 limb_index = i / 4;
        u32 shift = (i % 4) * 8;
        if (limb_index < BIGNUM_LIMBS) {
            a->limb[limb_index] |= ((u32)data[byte_index]) << shift;
        }
    }
}

/* result (2*BIGNUM_LIMBS limbs, so it can hold the full-width product
 * of two BIGNUM_LIMBS-limb numbers without overflowing) = a * b.
 * Schoolbook long multiplication -- O(n^2) in the number of limbs, but
 * n here is at most ~128, and this runs a handful of times per
 * handshake, not per packet. */
void bn_mul_wide(u32 result[2 * BIGNUM_LIMBS], const bignum_t *a, const bignum_t *b) {
    for (int i = 0; i < 2 * BIGNUM_LIMBS; i++) result[i] = 0;
    int a_len = bn_used_limbs(a);
    int b_len = bn_used_limbs(b);
    for (int i = 0; i < a_len; i++) {
        if (a->limb[i] == 0) continue;
        u64 carry = 0;
        for (int j = 0; j < b_len; j++) {
            u64 prod = (u64)a->limb[i] * (u64)b->limb[j] + (u64)result[i + j] + carry;
            result[i + j] = (u32)prod;
            carry = prod >> 32;
        }
        int k = i + b_len;
        while (carry) {
            u64 sum = (u64)result[k] + carry;
            result[k] = (u32)sum;
            carry = sum >> 32;
            k++;
        }
    }
}

void bn_mod_wide(bignum_t *result, const u32 wide[2 * BIGNUM_LIMBS], const bignum_t *mod) {
    bignum_t rem;
    bn_zero(&rem);

    int top_bit = bn_wide_bit_length(wide);
    /* Work limb count: enough to hold both the remainder (which never
     * exceeds mod, by construction below) and the shifted-in bits from
     * wide -- mod's own limb count plus one guard limb for the
     * shift-then-compare step is always sufficient, and staying within
     * that range (instead of BIGNUM_LIMBS) is what actually makes this
     * fast for moduli much smaller than this type's 4096-bit capacity. */
    int work_limbs = bn_used_limbs(mod) + 1;
    if (work_limbs > BIGNUM_LIMBS) work_limbs = BIGNUM_LIMBS;

    for (int bit = top_bit; bit >= 0; bit--) {
        u32 carry = 0;
        for (int i = 0; i < work_limbs; i++) {
            u32 new_carry = rem.limb[i] >> 31;
            rem.limb[i] = (rem.limb[i] << 1) | carry;
            carry = new_carry;
        }
        u32 word = wide[bit / 32];
        u32 in_bit = (word >> (bit % 32)) & 1;
        rem.limb[0] |= in_bit;

        if (bn_cmp(&rem, mod) >= 0) {
            bignum_t tmp;
            bn_sub(&tmp, &rem, mod);
            rem = tmp;
        }
    }
    *result = rem;
}

/* result = base^exp mod m, via left-to-right square-and-multiply.
 * `exp` is given as a plain u32 rather than a bignum -- every exponent
 * this kernel's TLS client ever raises anything to is a small public
 * RSA exponent (65537, universally, in every certificate that will
 * ever cross this code path), never a multi-limb secret exponent, so
 * there's no reason for this function's signature to pretend
 * otherwise. */
void bn_modpow_u32exp(bignum_t *result, const bignum_t *base, u32 exp, const bignum_t *m) {
    bignum_t acc;
    bn_zero(&acc);
    acc.limb[0] = 1; /* acc = 1 */

    bignum_t b = *base;
    /* Reduce base mod m first -- callers may pass a base that's
     * already < m (the normal case for RSA, since the message is
     * always smaller than the modulus), but this keeps the function
     * correct even if that invariant is ever violated. */
    if (bn_cmp(&b, m) >= 0) {
        u32 wide[2 * BIGNUM_LIMBS];
        for (int i = 0; i < BIGNUM_LIMBS; i++) wide[i] = b.limb[i];
        for (int i = BIGNUM_LIMBS; i < 2 * BIGNUM_LIMBS; i++) wide[i] = 0;
        bn_mod_wide(&b, wide, m);
    }

    /* Find the highest set bit of exp so we start the square-and-
     * multiply loop at the right place instead of wasting squarings on
     * leading zero bits. */
    int top_bit = -1;
    for (int i = 31; i >= 0; i--) {
        if (exp & (1u << i)) { top_bit = i; break; }
    }

    for (int i = top_bit; i >= 0; i--) {
        bignum_t sq;
        bn_mulmod(&sq, &acc, &acc, m);
        acc = sq;
        if (exp & (1u << i)) {
            bignum_t mul;
            bn_mulmod(&mul, &acc, &b, m);
            acc = mul;
        }
    }
    *result = acc;
}

/* result = (a + b) mod m. Valid whenever a<m and b<m (true for every
 * caller in this client): then a+b<2m, so at most one conditional
 * subtraction of m is ever needed to bring it back into range --
 * cheaper than a full division-based reduction, and correct precisely
 * because both inputs are already-reduced field elements, not
 * arbitrary sums. */
void bn_addmod(bignum_t *result, const bignum_t *a, const bignum_t *b, const bignum_t *m) {
    bignum_t sum;
    bn_add(&sum, a, b);
    if (bn_cmp(&sum, m) >= 0) {
        bignum_t reduced;
        bn_sub(&reduced, &sum, m);
        *result = reduced;
    } else {
        *result = sum;
    }
}

/* Same square-and-multiply as bn_modpow_u32exp, generalized to a
 * full-width bignum exponent instead of a plain u32 -- needed for
 * X25519's modular inverse step (raising to p-2, a 255-bit exponent,
 * via Fermat's little theorem), which is the one place in this client
 * an exponent doesn't fit comfortably in 32 bits. bn_modpow_u32exp()
 * itself stays as its own function rather than becoming a thin wrapper
 * around this one, since RSA's small public exponent is the overwhelmingly
 * common case and deserves not to pay for iterating a multi-hundred-bit
 * exponent representation just to process 17 significant bits of it. */
void bn_modpow(bignum_t *result, const bignum_t *base, const bignum_t *exp, const bignum_t *m) {
    bignum_t acc;
    bn_zero(&acc);
    acc.limb[0] = 1;

    bignum_t b = *base;
    if (bn_cmp(&b, m) >= 0) {
        u32 wide[2 * BIGNUM_LIMBS];
        for (int i = 0; i < BIGNUM_LIMBS; i++) wide[i] = b.limb[i];
        for (int i = BIGNUM_LIMBS; i < 2 * BIGNUM_LIMBS; i++) wide[i] = 0;
        bn_mod_wide(&b, wide, m);
    }

    int top_bit = bn_bit_length(exp) - 1;
    for (int i = top_bit; i >= 0; i--) {
        bignum_t sq;
        bn_mulmod(&sq, &acc, &acc, m);
        acc = sq;
        int limb_idx = i / 32, bit_idx = i % 32;
        if (exp->limb[limb_idx] & (1u << bit_idx)) {
            bignum_t mul;
            bn_mulmod(&mul, &acc, &b, m);
            acc = mul;
        }
    }
    *result = acc;
}

