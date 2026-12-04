/* SPDX-License-Identifier: GPL-3.0-only */
/* Every cryptography module of src/security/crypto/ compiled into the host test's own translation unit. Since 1.1-alpha-15 a module is a
 * header + a .c, so including the header no longer brings the code along (it used to, when every module was one static header). */
#ifndef HOST_CRYPTO_ALL_H
#define HOST_CRYPTO_ALL_H
#include "../../src/security/crypto/sha256.c"
#include "../../src/security/crypto/sha512.c"
#include "../../src/security/crypto/hmac_sha256.c"
#include "../../src/security/crypto/hmac_sha384.c"
#include "../../src/security/crypto/aes.c"
#include "../../src/security/crypto/gcm.c"
#include "../../src/security/crypto/bignum.c"
#include "../../src/security/crypto/ecc.c"
#include "../../src/security/crypto/x25519.c"
#include "../../src/security/crypto/asn1.c"
#include "../../src/security/crypto/pkcs1.c"
#include "../../src/security/crypto/x509.c"
#endif
