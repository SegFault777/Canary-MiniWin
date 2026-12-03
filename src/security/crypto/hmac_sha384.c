/* SPDX-License-Identifier: GPL-3.0-only */
/* hmac_sha384.c -- the definitions of security/crypto/hmac_sha384.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "security/crypto/hmac_sha384.h"
#include "kernel/types.h"
#include "security/crypto/sha512.h"

void hmac_sha384(const u8 *key, u32 key_len,
                               const u8 *msg, u32 msg_len,
                               u8 out[48]) {
    u8 key_block[HMAC_SHA384_BLOCK_SIZE];
    for (u32 i = 0; i < HMAC_SHA384_BLOCK_SIZE; i++) key_block[i] = 0;
    if (key_len > HMAC_SHA384_BLOCK_SIZE) {
        sha384(key, key_len, key_block);     /* oversized keys are hashed down first (48 bytes) */
    } else {
        for (u32 i = 0; i < key_len; i++) key_block[i] = key[i];
    }

    u8 ipad[HMAC_SHA384_BLOCK_SIZE], opad[HMAC_SHA384_BLOCK_SIZE];
    for (int i = 0; i < HMAC_SHA384_BLOCK_SIZE; i++) {
        ipad[i] = (u8)(key_block[i] ^ 0x36);
        opad[i] = (u8)(key_block[i] ^ 0x5c);
    }

    sha512_ctx_t ctx;
    u8 inner[48];
    sha384_init(&ctx);
    sha512_update(&ctx, ipad, HMAC_SHA384_BLOCK_SIZE);
    sha512_update(&ctx, msg, msg_len);
    sha384_final(&ctx, inner);

    sha384_init(&ctx);
    sha512_update(&ctx, opad, HMAC_SHA384_BLOCK_SIZE);
    sha512_update(&ctx, inner, 48);
    sha384_final(&ctx, out);
}

