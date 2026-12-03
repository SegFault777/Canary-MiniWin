/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef X25519_H
#define X25519_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "security/crypto/bignum.h"

/* ============================================================
 * x25519.h -- Curve25519 Diffie-Hellman, per RFC 7748. This is the key
 * exchange every modern TLS server actually wants: ECDHE_RSA cipher
 * suites use this curve (or occasionally NIST P-256, which this file
 * does not implement -- see src/net/tls/tls.h's cipher suite negotiation
 * comment for why sticking to X25519 alone is a deliberate, not lazy,
 * choice) to derive a fresh shared secret every connection, giving
 * forward secrecy that plain RSA key transport never could. Discovered
 * the hard way during this client's development: a modern
 * security-conscious server flatly refused a TLS_RSA_* handshake with
 * "handshake failure" -- non-forward-secret key exchange has been
 * falling out of favor industry-wide for years, and X25519 support is
 * what actually lets this client talk to the real web.
 *
 * Implemented as the textbook Montgomery ladder over GF(2^255-19),
 * built on the same bignum_t/bn_mulmod machinery src/security/crypto/bignum.h
 * already uses for RSA -- reusing already-tested modular arithmetic
 * instead of writing Curve25519-specific fast-reduction tricks (the
 * usual reason real implementations avoid generic bignum code here is
 * speed; this client's "once per handshake, not in a hot loop" stance
 * on RSA applies equally well to a single scalar multiplication).
 * ============================================================ */

#define X25519_A24_CONSTANT 121665u   /* (486662-2)/4, Curve25519's own
                                       * curve-equation constant -- this
                                       * exact value is baked into
                                       * RFC 7748's ladder step formula,
                                       * not something a caller ever
                                       * needs to know or change */

/* p = 2^255 - 19, the field Curve25519 lives over. */
static inline void x25519_prime(bignum_t *p) {
    u8 p_bytes[32] = {
        0x7f,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
        0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
        0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xff,
        0xff,0xff,0xff,0xff,0xff,0xff,0xff,0xed,
    };
    bn_from_bytes_be(p, p_bytes, 32);
}

/* Applies RFC 7748's mandatory "clamping" to a raw 32-byte scalar
 * before using it as a Curve25519 private key: clear the low 3 bits
 * (forces the scalar to a multiple of the curve's cofactor, 8 --
 * defends against small-subgroup attacks), clear the top bit (keeps
 * the scalar under 2^255), and set the second-highest bit (a
 * side-channel-timing consideration from the original design that
 * also conveniently pins the ladder's iteration count). Every X25519
 * implementation does exactly this, unconditionally -- it isn't
 * optional, and skipping it isn't "simpler," it's a different and
 * weaker function that shouldn't be called X25519. */
static inline void x25519_clamp(u8 k[32]) {
    k[0] &= 248;
    k[31] &= 127;
    k[31] |= 64;
}

/* One Curve25519 scalar multiplication: out = scalar * u_point, all as
 * 32-byte little-endian values (the wire format RFC 7748 and TLS's key
 * share extensions both use -- note this is the OPPOSITE byte order
 * from the big-endian convention every RSA-related function in this
 * client's other headers uses; Curve25519 inherited little-endian from
 * its original reference implementation, and fighting that convention
 * would only make this file harder to cross-check against RFC 7748's
 * own worked examples). `scalar` is clamped internally -- callers pass
 * their raw private key bytes, not a pre-clamped value. */
void x25519_scalarmult(u8 out[32], const u8 scalar[32], const u8 u_point[32]);

/* Computes our own public key from a raw private key: scalarmult
 * against the curve's standard base point, u=9 (a single non-zero byte
 * followed by 31 zero bytes, little-endian -- RFC 7748's defined
 * starting point for every Curve25519 key generation). */
static inline void x25519_derive_public(u8 out_public[32], const u8 private_key[32]) {
    u8 base[32];
    base[0] = 9;
    for (int i = 1; i < 32; i++) base[i] = 0;
    x25519_scalarmult(out_public, private_key, base);
}

#endif
