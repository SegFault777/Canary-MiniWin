/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef X509_H
#define X509_H
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "security/crypto/asn1.h"
#include "security/crypto/bignum.h"
#include "security/crypto/sha256.h"
#include "security/crypto/pkcs1.h"
#include "security/crypto/ecc.h"

/* ============================================================
 * x509.h -- turns a DER-encoded X.509 certificate into the handful of
 * fields src/net/tls/tls.h actually needs to establish trust: who signed
 * it, what its public key is, whether it's still within its validity
 * window, whether it claims to be a CA, and whether it covers the
 * hostname we're trying to reach. Built entirely on asn1.h's generic
 * TLV walker -- this file just knows the specific *shape* of a
 * Certificate (RFC 5280's ASN.1 module), field by field, in the exact
 * order the spec lays them out.
 *
 * Signatures understood (pre-23): RSA PKCS#1 v1.5 with SHA-256/384/512 and
 * ECDSA with SHA-256/384/512, on RSA keys and on NIST P-256/P-384 keys --
 * enough for every public web CA chain in practice (Let's Encrypt, Google
 * Trust Services, Amazon, DigiCert, Sectigo, ...). Before that this file
 * knew only RSA + SHA-256, so any chain containing an ECDSA link or a
 * sha384WithRSA intermediate was reported as \"untrusted\". Anything still
 * unrecognized (SHA-1, RSA-PSS certificate signatures, other curves) is
 * parsed far enough to be recognized and rejected with a clear reason,
 * not silently mishandled.
 * ============================================================ */

#define X509_SIG_NONE      0
#define X509_SIG_RSA_PKCS1 1
#define X509_SIG_ECDSA     2

#define X509_MAX_NAME_LEN 512   /* raw DER bytes of issuer/subject Name --
                                 * kept as opaque bytes for equality
                                 * comparison between a cert's issuer and
                                 * its signer's subject, never decoded
                                 * into a human string except where we
                                 * specifically pull out a CN for
                                 * hostname fallback matching */

typedef struct {
    const u8 *tbs_data;   /* the exact bytes that were signed -- what
                           * gets hashed and checked against the
                           * signature */
    u32 tbs_len;

    u8  issuer[X509_MAX_NAME_LEN];
    u32 issuer_len;
    u8  subject[X509_MAX_NAME_LEN];
    u32 subject_len;

    /* Validity window, packed as YYYYMMDDHHMMSS into a single u64 so
     * "is now between not_before and not_after" is a plain integer
     * comparison -- no calendar math needed anywhere else in this
     * file. */
    u64 not_before;
    u64 not_after;

    bignum_t pubkey_modulus;
    u32 pubkey_exponent;
    int pubkey_valid;   /* 0 if the SPKI algorithm wasn't rsaEncryption --
                         * an ECDSA certificate, say -- in which case
                         * this cert can still be inspected but can
                         * never be used as an issuer (we have no ECDSA
                         * verification) or, if it's the leaf, means
                         * this connection can't proceed */

    /* An elliptic-curve public key (id-ecPublicKey), if that is what the SPKI
     * held: which named curve (TLS group id 23 = P-256, 24 = P-384; 0 = none or
     * an unsupported curve) and the uncompressed point 0x04||X||Y (65 or 97 bytes),
     * kept as a copy so the cert struct owns it. RSA keys leave this at 0. */
    u16 ec_group;
    u8  ec_point[97];
    u32 ec_point_len;

    /* How this certificate's own signature was made, decoded from the outer
     * signatureAlgorithm: the scheme (X509_SIG_RSA_PKCS1 / X509_SIG_ECDSA) and
     * the hash (PKCS1_HASH_*). Both nonzero = a combination this client can verify. */
    int sig_scheme;
    int sig_hash;

    u8  signature[512];   /* raw RSA signature bytes -- big enough for
                           * RSA-4096 (512 bytes); anything larger is
                           * outside what this client's bignum_t
                           * (BIGNUM_LIMBS) can represent anyway */
    u32 signature_len;
    int sig_alg_supported;   /* sha256WithRSAEncryption specifically --
                              * anything else and this cert can't be
                              * cryptographically verified by this
                              * client, full stop */

    /* keyUsage / critical-extension bookkeeping (rc-5): see x509_parse_extensions() */
    int has_key_usage;            /* a keyUsage extension is present... */
    u16 key_usage;                /* ...and these are its bits, bit i = RFC 5280's i-th named bit (digitalSignature = bit 0) */
    int has_unknown_critical;     /* a critical extension this client does not understand (or an extension block it could not read) */

    int is_ca;   /* basicConstraints CA:TRUE -- required for any cert
                 * used as an issuer partway up a chain; irrelevant for
                 * the leaf */

    /* subjectAltName's DNS entries, kept as a pointer into the original
     * cert buffer + length rather than copied out -- x509_matches_hostname()
     * walks this directly. NULL/0 if the extension wasn't present. */
    const u8 *san_ext_value;
    u32 san_ext_len;

    /* Raw CN, for the RFC-6125-sanctioned fallback of matching against
     * the Subject's commonName when there's no SAN extension at all
     * (rare among real CA-issued certs today, but not unheard of, and
     * cheap to support correctly rather than special-case away). */
    u8  cn[256];
    u32 cn_len;
} x509_cert_t;

/* Walks a certificate's Extensions [3] block looking for the ones this
 * client cares about (basicConstraints, subjectAltName); anything else
 * is skipped by its own length, same as everywhere else in this
 * parser. Extensions are OPTIONAL and only present in v3 certificates
 * -- effectively every certificate on the modern web, but this function
 * is simply never called for a cert that omits the block. */
#define X509_KU_DIGITAL_SIGNATURE  (1u << 0)
#define X509_KU_KEY_CERT_SIGN      (1u << 5)

/* Parses one DER-encoded Certificate into `cert`. Returns 1 on success
 * -- meaning "this is well-formed enough to inspect," NOT "this is
 * trustworthy": callers still need x509_verify_signature() and
 * x509_is_valid_now() and x509_matches_hostname() before trusting
 * anything this extracted. Returns 0 for a malformed encoding, or a
 * well-formed one using a field type this parser doesn't handle (an
 * INTEGER where a SEQUENCE was expected, say) -- either way, "cannot
 * safely proceed" rather than guessing. */
int x509_parse(const u8 *der, u32 der_len, x509_cert_t *cert);

/* Verifies that `cert` was signed by whoever holds the private key
 * matching (issuer_modulus, issuer_exponent) -- the actual "is this
 * link in the chain legitimate" check. Steps: raise the signature to
 * the issuer's public exponent mod their modulus (the RSA "public"
 * operation -- verification is always the cheap direction, no private
 * key needed on either side of this call), which should recover a
 * PKCS#1 v1.5 padded block; check the padding shape (0x00 0x01, a run
 * of 0xFF bytes, a 0x00 terminator); check what follows is exactly the
 * SHA-256 DigestInfo prefix; and check the 32 bytes after THAT equal
 * SHA-256(cert->tbs_data). Every one of those checks has to pass --
 * this function is the one place in the whole TLS client where a
 * single missed check turns "verified" into decorative theater, so
 * each step returns 0 immediately rather than falling through. */
/* Verifies that `cert` was signed by whoever holds the private key
 * matching (issuer_modulus, issuer_exponent) -- the actual "is this
 * link in the chain legitimate" check. Delegates the RSA-PKCS1v1.5-SHA256
 * unwrap-and-compare to pkcs1.h's pkcs1_verify_sha256(), applied to
 * exactly the tbsCertificate bytes this certificate claims were
 * signed. */
static inline int x509_verify_signature(const x509_cert_t *cert, const bignum_t *issuer_modulus, u32 issuer_exponent) {
    if (!cert->sig_alg_supported) return 0; /* not SHA-256+RSA -- we cannot check this */
    return pkcs1_verify_sha256(cert->tbs_data, cert->tbs_len,
                                cert->signature, cert->signature_len,
                                issuer_modulus, issuer_exponent);
}

/* Verifies that `cert` was signed by `issuer`: the single entry point that knows
 * both signature schemes. The issuer's KEY TYPE has to match the scheme -- an
 * ECDSA signature is only ever checked against an EC key, an RSA one against an
 * RSA key -- so a mismatched pairing fails instead of being coerced. The hash is
 * whatever the certificate's own signatureAlgorithm declared. */
int x509_verify_signed_by(const x509_cert_t *cert, const x509_cert_t *issuer);

/* True if this certificate carries a public key this client can use for anything
 * (an RSA key, or an EC key on a supported curve). */
static inline int x509_has_usable_key(const x509_cert_t *cert) {
    return cert->pubkey_valid || cert->ec_group != 0;
}

static inline int x509_is_valid_now(const x509_cert_t *cert, u64 now_packed) {
    return now_packed >= cert->not_before && now_packed <= cert->not_after;
}

static inline int x509_ascii_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

/* Checks whether `cert` is valid for `hostname` -- walks
 * subjectAltName's dNSName entries if the extension is present (the
 * only place a modern, CA/Browser-Forum-compliant certificate is
 * supposed to carry hostnames), and falls back to the Subject's
 * commonName only when there's no SAN extension at all, per RFC 6125's
 * grudging allowance for that legacy case. A cert with a SAN extension
 * that simply doesn't list this hostname is correctly rejected even if
 * its CN happens to match -- modern verification doesn't consult CN
 * once SAN exists, and neither does this function. */
int x509_matches_hostname(const x509_cert_t *cert, const char *hostname);

/* Byte-for-byte comparison of one cert's issuer Name against another's
 * subject Name -- the link that lets a chain be walked: "cert A's
 * issuer is exactly cert B's subject" is what justifies even attempting
 * to verify A's signature against B's public key in the first place. */
static inline int x509_issuer_matches_subject(const x509_cert_t *child, const x509_cert_t *parent) {
    if (child->issuer_len != parent->subject_len) return 0;
    for (u32 i = 0; i < child->issuer_len; i++) {
        if (child->issuer[i] != parent->subject[i]) return 0;
    }
    return 1;
}

/* May this certificate be used as a TLS SERVER's end-entity certificate with the ECDHE suites this client offers?
 * No unknown critical extension, and -- if it carries a keyUsage -- digitalSignature must be allowed (the server
 * signs its ServerKeyExchange with the certificate's key). A certificate with no keyUsage is unrestricted. */
static inline int x509_leaf_extensions_ok(const x509_cert_t *c) {
    if (c->has_unknown_critical) return 0;
    if (c->has_key_usage && !(c->key_usage & X509_KU_DIGITAL_SIGNATURE)) return 0;
    return 1;
}

/* May this certificate vouch for another one (act as an issuer partway up a chain)? basicConstraints must say
 * CA:TRUE, no unknown critical extension, and -- if it carries a keyUsage -- keyCertSign must be allowed. A CA
 * certificate whose keyUsage lacks keyCertSign was not issued to sign certificates, whatever basicConstraints says. */
static inline int x509_ca_extensions_ok(const x509_cert_t *c) {
    if (!c->is_ca || c->has_unknown_critical) return 0;
    if (c->has_key_usage && !(c->key_usage & X509_KU_KEY_CERT_SIGN)) return 0;
    return 1;
}

#endif
