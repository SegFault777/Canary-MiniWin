/* SPDX-License-Identifier: GPL-3.0-only */
/* asn1.c -- the definitions of security/crypto/asn1.h (split from the header in 1.1-alpha-15: the header keeps the types, the macros and the declarations). */
#include "security/crypto/asn1.h"
#include "kernel/types.h"

/* Parses one TLV starting at `data` (with `max_len` bytes available,
 * so this never reads past the end of whatever buffer it was handed).
 * Returns 1 on success, 0 on a malformed/truncated encoding -- checked
 * by every caller, since a hostile or corrupted certificate is exactly
 * the kind of input this function has to not crash on. */
int asn1_parse_tlv(const u8 *data, u32 max_len, asn1_tlv_t *out) {
    if (max_len < 2) return 0;
    out->tag = data[0];
    u32 pos = 1;

    u8 len_byte = data[pos++];
    u32 len;
    if (len_byte < 0x80) {
        /* short form: the length IS this byte */
        len = len_byte;
    } else {
        /* long form: low 7 bits of len_byte say how many following
         * bytes encode the actual length, big-endian */
        u8 num_len_bytes = (u8)(len_byte & 0x7F);
        if (num_len_bytes == 0 || num_len_bytes > 4) return 0; /* 0 = indefinite
                                                                 * length, which DER
                                                                 * (unlike BER)
                                                                 * never uses -- and
                                                                 * >4 bytes of length
                                                                 * would describe
                                                                 * something bigger
                                                                 * than any cert this
                                                                 * client will ever
                                                                 * see, so treat it as
                                                                 * malformed rather
                                                                 * than try to
                                                                 * represent it */
        if (pos + num_len_bytes > max_len) return 0;
        len = 0;
        for (u8 i = 0; i < num_len_bytes; i++) len = (len << 8) | data[pos++];
    }

    /* declared length runs past what we actually have. Subtracted, not added: pos <= max_len holds here, and `pos + len` wraps for a 4-byte length near 0xFFFFFFFF,
     * which made the check pass with next == the start of the element and froze x509_parse() (Issue #2). */
    if (len > max_len - pos) return 0;

    out->len = len;
    out->value = data + pos;
    out->next = data + pos + len;
    return 1;
}

