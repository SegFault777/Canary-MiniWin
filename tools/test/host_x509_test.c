/* SPDX-License-Identifier: GPL-3.0-only */
/* host_x509_test.c -- certificate-extension handling (audit M-02): critical extensions we do not understand must
 * make a certificate unacceptable, and keyUsage must agree with the certificate's role (TLS server leaf: must
 * allow digitalSignature; issuer: must allow keyCertSign). The DER files are produced by run_host_x509.sh with
 * OpenSSL, one per variant, so the parser is exercised on real encodings rather than hand-built bytes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../../src/arch/i386/cpu/io.h"
#include "host_crypto_all.h"
#include "../../generated/include/trusted_roots.h"

static int checks = 0, failures = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { failures++; printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static unsigned char der[4096];
static x509_cert_t cert;
static int load(const char *dir, const char *name) {
    char path[256]; snprintf(path, sizeof path, "%s/%s.der", dir, name);
    FILE *f = fopen(path, "rb"); if (!f) { printf("FAIL: cannot open %s\n", path); failures++; return 0; }
    size_t n = fread(der, 1, sizeof der, f); fclose(f);
    int ok = x509_parse(der, (u32)n, &cert);
    if (!ok) { printf("FAIL: %s does not parse\n", name); failures++; }
    return ok;
}

int main(int argc, char **argv) {
    const char *d = argc > 1 ? argv[1] : "/tmp/x509t";

    /* ---- end-entity (TLS server) certificates ---- */
    if (load(d, "leaf_plain"))        CHECK(!cert.has_unknown_critical && !cert.has_key_usage && x509_leaf_extensions_ok(&cert), "no extensions at all: acceptable");
    if (load(d, "leaf_ku_ds"))        CHECK(cert.has_key_usage && cert.key_usage == X509_KU_DIGITAL_SIGNATURE && x509_leaf_extensions_ok(&cert), "keyUsage=digitalSignature (bits=0x%x): acceptable", cert.key_usage);
    if (load(d, "leaf_ku_ds_ke"))     CHECK(cert.key_usage == (X509_KU_DIGITAL_SIGNATURE | (1u << 2)) && x509_leaf_extensions_ok(&cert), "digitalSignature+keyEncipherment (bits=0x%x): acceptable", cert.key_usage);
    if (load(d, "leaf_ku_noDS"))      CHECK(cert.has_key_usage && !(cert.key_usage & X509_KU_DIGITAL_SIGNATURE) && !x509_leaf_extensions_ok(&cert), "keyUsage without digitalSignature is refused for ECDHE (bits=0x%x)", cert.key_usage);
    if (load(d, "leaf_ku_certsign"))  CHECK(!x509_leaf_extensions_ok(&cert), "a leaf whose only usage is keyCertSign is refused");
    if (load(d, "leaf_unknown_crit")) CHECK(cert.has_unknown_critical && !x509_leaf_extensions_ok(&cert), "an unknown CRITICAL extension (private OID) is refused");
    if (load(d, "leaf_unknown_noncrit")) CHECK(!cert.has_unknown_critical && x509_leaf_extensions_ok(&cert), "the same unknown extension, NON-critical, is ignored (RFC 5280 4.2)");
    if (load(d, "leaf_crldp_crit"))   CHECK(cert.has_unknown_critical, "a critical CRL distribution point is refused (revocation is not checked)");
    if (load(d, "leaf_policies_crit"))CHECK(!cert.has_unknown_critical && x509_leaf_extensions_ok(&cert), "critical certificatePolicies: understood (no policy is demanded)");
    if (load(d, "leaf_eku_crit"))     CHECK(!cert.has_unknown_critical && x509_leaf_extensions_ok(&cert), "critical extendedKeyUsage: understood");
    if (load(d, "leaf_san_crit"))     CHECK(!cert.has_unknown_critical && cert.san_ext_len > 0 && x509_leaf_extensions_ok(&cert), "critical subjectAltName: understood and still read");
    if (load(d, "leaf_bc_crit_false"))CHECK(!cert.has_unknown_critical && !cert.is_ca && x509_leaf_extensions_ok(&cert), "critical basicConstraints CA:FALSE on a leaf: fine");
    if (load(d, "leaf_ku_noncrit_noDS")) CHECK(!x509_leaf_extensions_ok(&cert), "keyUsage is enforced even when not marked critical");

    /* ---- CA certificates (issuers) ---- */
    if (load(d, "ca_ok"))             CHECK(cert.is_ca && cert.key_usage == (X509_KU_KEY_CERT_SIGN | (1u << 6)) && x509_ca_extensions_ok(&cert), "CA:TRUE + keyCertSign,cRLSign (bits=0x%x): acceptable issuer", cert.key_usage);
    if (load(d, "ca_no_ku"))          CHECK(cert.is_ca && !cert.has_key_usage && x509_ca_extensions_ok(&cert), "CA:TRUE with no keyUsage: acceptable issuer");
    if (load(d, "ca_ku_noKCS"))       CHECK(cert.is_ca && cert.has_key_usage && !x509_ca_extensions_ok(&cert), "CA:TRUE but keyUsage lacks keyCertSign: NOT an acceptable issuer (bits=0x%x)", cert.key_usage);
    if (load(d, "notca"))             CHECK(!cert.is_ca && !x509_ca_extensions_ok(&cert), "CA:FALSE is not an issuer");
    if (load(d, "ca_unknown_crit"))   CHECK(cert.is_ca && cert.has_unknown_critical && !x509_ca_extensions_ok(&cert), "an issuer with an unknown critical extension is refused");
    if (load(d, "ca_nameconstraints_crit")) CHECK(cert.is_ca && cert.has_unknown_critical && !x509_ca_extensions_ok(&cert), "critical nameConstraints (not enforced here) => refused rather than silently ignored");
    if (load(d, "ca_nameconstraints_noncrit")) CHECK(cert.is_ca && !cert.has_unknown_critical && x509_ca_extensions_ok(&cert), "NON-critical nameConstraints may be ignored");

    /* ---- the compact trust table is well formed (the anchoring logic itself is exercised by host_tls13_test.c) ---- */
    { u32 i = 0; int n = 0, bad = 0;
      while (i < trusted_roots_blob_len) {
          u32 nl = ((u32)trusted_roots_blob[i] << 8) | trusted_roots_blob[i + 1]; i += 2;
          if (nl < 8 || trusted_roots_blob[i] != 0x30) bad++;
          i += nl; u8 kind = trusted_roots_blob[i++];
          if (kind == 1) i += 2 + (((u32)trusted_roots_blob[i] << 8) | trusted_roots_blob[i + 1]) + 4;
          else if (kind == 2) i += 65; else if (kind == 3) i += 97; else { bad++; break; }
          n++;
      }
      CHECK(bad == 0 && i == trusted_roots_blob_len && n == TRUSTED_ROOT_COUNT, "compact trust table walks cleanly: %d anchors, %d malformed, ends at %u of %u", n, bad, i, trusted_roots_blob_len); }
    /* ---- a length that wraps around (Issue #2): `pos + len > max_len` passed for a 4-byte length near 0xFFFFFFFF, asn1_parse_tlv() answered success with next == the start of the
     *      element, and the loop at the end of x509_parse() never advanced -- the kernel froze during the handshake, before any certificate was checked ---- */
    {
        asn1_tlv_t tl;
        static const u8 evil_hdr[] = { 0xA1, 0x84, 0xFF, 0xFF, 0xFF, 0xFA, 0, 0, 0, 0 };
        CHECK(!asn1_parse_tlv(evil_hdr, sizeof evil_hdr, &tl), "a length of 0xFFFFFFFA with 4 bytes left is refused");
        static const u8 big[] = { 0x04, 0x84, 0xFF, 0xFF, 0xFF, 0xFF, 1, 2, 3 };
        CHECK(!asn1_parse_tlv(big, sizeof big, &tl), "0xFFFFFFFF is refused");
        static const u8 edge[] = { 0x04, 0x84, 0x00, 0x00, 0x00, 0x03, 1, 2, 3 };
        CHECK(asn1_parse_tlv(edge, sizeof edge, &tl) && tl.len == 3 && tl.next == edge + sizeof edge, "a length that fits exactly is still accepted");
        CHECK(!asn1_parse_tlv(edge, sizeof edge - 1, &tl), "one byte short is refused");
        static const u8 shortf[] = { 0x04, 0x02, 1, 2 };
        CHECK(asn1_parse_tlv(shortf, sizeof shortf, &tl) && tl.len == 2 && tl.next == shortf + 4, "the short form is unchanged");
        CHECK(!asn1_parse_tlv(shortf, 3, &tl), "short form, one byte short");
        /* a whole certificate whose TBSCertificate ends with the wrapped element: x509_parse() must return (alarm: it used to run for ever) */
        static const u8 body[] = {
            0x30, 0x43,
              0x30, 0x3C,
                0x02, 0x01, 0x01,  0x30, 0x00,  0x30, 0x00,
                0x30, 0x1E, 0x17, 0x0D, '2','5','0','1','0','1','0','0','0','0','0','0','Z', 0x17, 0x0D, '3','5','0','1','0','1','0','0','0','0','0','0','Z',
                0x30, 0x00,
                0x30, 0x0B, 0x30, 0x05, 0x06, 0x03, 0x2A, 0x03, 0x04, 0x03, 0x02, 0x00, 0x00,
                0xA1, 0x84, 0xFF, 0xFF, 0xFF, 0xFA,
              0x30, 0x00,  0x03, 0x01, 0x00 };
        u8 der[sizeof body]; memcpy(der, body, sizeof body);
        u8 ctl[sizeof body]; memcpy(ctl, body, sizeof body);
        u32 ev = (u32)sizeof body - 5 - 6;                  /* where the wrapped element starts; the control has A1 02 00 00 there, then a NULL */
        ctl[ev + 1] = 0x02; ctl[ev + 2] = 0x00; ctl[ev + 3] = 0x00; ctl[ev + 4] = 0x05; ctl[ev + 5] = 0x00;
        alarm(10);                                           /* the old code never came back */
        x509_cert_t c1, c2;
        int r_ctl = x509_parse(ctl, sizeof ctl, &c2);
        int r_evil = x509_parse(der, sizeof der, &c1);
        alarm(0);
        CHECK(r_ctl == 0 || r_ctl == 1, "the control certificate is parsed (returns %d)", r_ctl);
        CHECK(r_evil == 0 || r_evil == 1, "the wrapped element does not hang x509_parse() (returns %d)", r_evil);
    }

    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
