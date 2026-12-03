/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef TLS_H
#define TLS_H
#include "arch/i386/mm/memmap.h"
#include "kernel/types.h"
#include "arch/i386/cpu/io.h"
#include "security/crypto/sha256.h"
#include "security/crypto/hmac_sha256.h"
#include "security/crypto/aes.h"
#include "security/crypto/gcm.h"
#include "security/crypto/bignum.h"
#include "security/crypto/x25519.h"
#include "security/crypto/x509.h"
#include "security/crypto/pkcs1.h"
#include "security/crypto/sha512.h"
#include "security/crypto/hmac_sha384.h"
#include "security/crypto/ecc.h"
#include "trusted_roots.h"
#ifdef MW_TLS_TEST_ROOTS
#include MW_TLS_TEST_ROOTS   /* defines MW_TEST_ROOT_COUNT, mw_test_roots[], mw_test_root_lens[] */
#endif
#include "net/tcp/tcp.h"
#include "drivers/serial/serial.h"

/* ============================================================
 * tls.h -- TLS 1.2, one cipher suite only:
 * TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256 (0xC02F). X25519 for key
 * exchange, RSA-PKCS1v1.5-SHA256 for authenticating the exchange (and
 * the certificate chain that backs it), AES-128-GCM for the record
 * cipher, SHA-256 for the handshake PRF.
 *
 * This is NOT the cipher suite this client started development with --
 * see the earlier design notes for TLS_RSA_WITH_AES_128_CBC_SHA256 (no
 * forward secrecy, RSA key transport instead of ECDHE). That suite was
 * abandoned after a real, security-conscious HTTPS endpoint flatly
 * rejected it with a handshake_failure alert during testing: static RSA
 * key exchange has fallen out of favor industry-wide for lacking
 * forward secrecy, and enough of the real web has dropped it that a
 * TLS client without ECDHE genuinely can't reach much of it anymore.
 * ECDHE_RSA with AES-GCM is the suite that actually works against real
 * servers today, so that's what got built, cipher-math complexity be
 * damned.
 *
 * Everything this client does NOT support -- and simply refuses,
 * rather than pretends to handle -- follows from that one cipher
 * suite: no TLS 1.3 (a different-enough protocol that "TLS 1.2 client,
 * pick one suite" doesn't extend to it for free), no ECDSA
 * certificates, no session resumption, no renegotiation, no client
 * certificates, no ALPN. A server that requires any of those fails
 * this connection cleanly (TLS_STATE_FAILED, a specific reason logged)
 * rather than silently misbehaving.
 * ============================================================ */

#define TLS_VERSION_1_2 0x0303

#define TLS_CONTENT_CHANGE_CIPHER_SPEC 20
#define TLS_CONTENT_ALERT              21
#define TLS_CONTENT_HANDSHAKE          22
#define TLS_CONTENT_APPLICATION_DATA   23

#define TLS_HS_HELLO_REQUEST        0
#define TLS_HS_CLIENT_HELLO         1
#define TLS_HS_SERVER_HELLO         2
#define TLS_HS_CERTIFICATE          11
#define TLS_HS_SERVER_KEY_EXCHANGE  12
#define TLS_HS_CERTIFICATE_REQUEST  13
#define TLS_HS_SERVER_HELLO_DONE    14
#define TLS_HS_CERTIFICATE_VERIFY   15
#define TLS_HS_CLIENT_KEY_EXCHANGE  16
#define TLS_HS_FINISHED             20

/* Cipher suites this client offers, in preference order. All four are TLS 1.2 ECDHE AEAD suites
 * -- forward secret, GCM -- differing in (a) what signs the key exchange, the server certificate's
 * key type (ECDSA vs RSA) and (b) the AES key size / hash (128+SHA-256 vs 256+SHA-384). Before
 * pre-24 only the last-but-one (0xC02F) was offered, so any server whose certificate is ECDSA --
 * most Google/Cloudflare-fronted sites -- had no suite in common with us and answered
 * handshake_failure. */
#define TLS_SUITE_ECDHE_ECDSA_AES128_GCM_SHA256 0xC02B
#define TLS_SUITE_ECDHE_ECDSA_AES256_GCM_SHA384 0xC02C
#define TLS_SUITE_ECDHE_RSA_AES128_GCM_SHA256   0xC02F
#define TLS_SUITE_ECDHE_RSA_AES256_GCM_SHA384   0xC030

static inline int tls_suite_supported(u16 s) {
    return s == TLS_SUITE_ECDHE_ECDSA_AES128_GCM_SHA256 || s == TLS_SUITE_ECDHE_ECDSA_AES256_GCM_SHA384 ||
           s == TLS_SUITE_ECDHE_RSA_AES128_GCM_SHA256   || s == TLS_SUITE_ECDHE_RSA_AES256_GCM_SHA384;
}
static inline int tls_suite_is_ecdsa(u16 s)  { return s == TLS_SUITE_ECDHE_ECDSA_AES128_GCM_SHA256 || s == TLS_SUITE_ECDHE_ECDSA_AES256_GCM_SHA384; }
/* TLS 1.3 (RFC 8446) suites: the cipher is independent of the certificate type (the key exchange is always (EC)DHE and
 * the server's CertificateVerify signs the transcript), so there are only two -- AES-128-GCM/SHA-256 and AES-256-GCM/SHA-384. */
#define TLS13_SUITE_AES128_GCM_SHA256 0x1301
#define TLS13_SUITE_AES256_GCM_SHA384 0x1302
#define TLS_VERSION_1_3 0x0304
static inline int tls_suite13_supported(u16 s) { return s == TLS13_SUITE_AES128_GCM_SHA256 || s == TLS13_SUITE_AES256_GCM_SHA384; }
static inline int tls_suite_is_sha384(u16 s) { return s == TLS_SUITE_ECDHE_ECDSA_AES256_GCM_SHA384 || s == TLS_SUITE_ECDHE_RSA_AES256_GCM_SHA384 || s == TLS13_SUITE_AES256_GCM_SHA384; }
static inline int tls_suite_key_len(u16 s)   { return tls_suite_is_sha384(s) ? 32 : 16; }   /* AES-256 vs AES-128 */

/* Named groups (RFC 8422): the elliptic curves the ephemeral key exchange may run on. */
#define TLS_COOKIE_MAX      255          /* the largest HRR cookie we keep; real servers send 30-100 bytes */
#define TLS_GROUP_SECP256R1 0x0017
#define TLS_GROUP_SECP384R1 0x0018
#define TLS_GROUP_X25519    0x001D

#define TLS_MAX_RECORD_PLAINTEXT 16384   /* TLS spec's own per-record cap */
/* RFC 5246 6.2.3: a ciphertext fragment may exceed the plaintext cap by at most 2048 bytes (MAC/padding/nonce/tag
 * expansion). Anything longer than this is not a TLS 1.2 record, whatever its header claims. */
#define TLS_MAX_RECORD_CIPHERTEXT (TLS_MAX_RECORD_PLAINTEXT + 2048)
/* rx_raw MUST be able to hold one complete record even at the maximum
 * legal size -- 5-byte header + 8-byte explicit nonce + up to 16384
 * bytes of plaintext + 16-byte GCM tag = 16413 bytes worst case. A
 * buffer smaller than that isn't just slow for large responses, it's
 * an outright deadlock: tls_process_raw_buffer() correctly waits for a
 * record's declared length to fully arrive before processing it (this
 * is *correct* stream-reassembly behavior, not a bug), but if that
 * length can never fit in the buffer at all, "wait for more data" never
 * resolves -- discovered exactly this way, testing against a real
 * server that (reasonably) sent its response as one large record. Sized
 * with a little headroom above the bare minimum for whatever of the
 * next record's bytes TCP happens to deliver in the same read. */
#define TLS_RX_RAW_BUF_SIZE   MW_TLS_RAW_SIZE   /* 20KB: 16413-byte max record + headroom */
#define TLS_HS_BUF_SIZE       MW_TLS_HS_SIZE  /* 32KB (was 8KB): reassembled handshake-content bytes,
                                       * not yet split into messages -- real
                                       * certificate chains (a leaf plus one
                                       * or two intermediates) run a few KB;
                                       * this has comfortable headroom above
                                       * anything actually observed */
#define TLS_APP_RECV_BUF_SIZE MW_TLS_APP_SIZE /* 32KB (was 4KB) -- NOT sized for a worst-case 16384-byte
                                      * record -- see tls_process_raw_buffer()'s
                                      * application_data handling, which
                                      * truncates (keeps the first
                                      * TLS_APP_RECV_BUF_SIZE bytes, discards
                                      * the rest) rather than treating an
                                      * oversized response as fatal. This
                                      * matches https.h's own response
                                      * buffer size, which matches http.h's
                                      * -- this client only ever previews a
                                      * page's opening bytes, so keeping
                                      * app_recv sized for that instead of
                                      * for "the biggest single record TLS
                                      * legally allows" saves real BSS
                                      * budget for a limit this client
                                      * already imposes one layer up anyway. */
#define TLS_CHAIN_MAX 5              /* (was 3) leaf + up to four intermediates/root. Some servers send a cross-signed extra.
                                      * Real chains are overwhelmingly 2-3
                                      * certificates (a server sending
                                      * leaf+intermediate and trusting the
                                      * client already has the root is the
                                      * common case; leaf+intermediate+root
                                      * explicitly, as this client's own
                                      * test network happened to send, is
                                      * the other common case) -- a server
                                      * sending a longer chain than that
                                      * fails cleanly here rather than
                                      * following it. */

typedef enum {
    TLS_CLOSED = 0,
    TLS_WAIT_TCP,             /* underlying tcp_connect() not ESTABLISHED yet */
    TLS_CLIENT_HELLO_SENT,    /* waiting for ServerHello..ServerHelloDone */
    TLS_CLIENT_FINISHED_SENT, /* waiting for server's ChangeCipherSpec+Finished */
    TLS_ESTABLISHED,
    TLS_FAILED,
} tls_state_t;

/* Why a handshake failed -- kept as plain reason codes rather than only
 * a serial-log line, so a caller (kernel.c's MiniWeb, eventually) can
 * show something more specific than "it didn't work." */
typedef enum {
    TLS_FAIL_NONE = 0,
    TLS_FAIL_TCP,
    TLS_FAIL_UNEXPECTED_MESSAGE,
    TLS_FAIL_UNSUPPORTED_CIPHER_SUITE,   /* server picked something other
                                          * than the one suite we offered --
                                          * shouldn't happen since we only
                                          * offer one, but a server that
                                          * echoes back nonsense gets
                                          * caught here rather than trusted */
    TLS_FAIL_UNSUPPORTED_CURVE,          /* ServerKeyExchange named a curve
                                          * other than x25519 */
    TLS_FAIL_CERT_PARSE,
    TLS_FAIL_CERT_CHAIN,                 /* a link in the chain didn't
                                          * verify (wrong issuer, bad
                                          * signature, expired, ...) */
    TLS_FAIL_CERT_UNTRUSTED,             /* chain is internally consistent
                                          * but doesn't reach any of our
                                          * embedded trusted roots */
    TLS_FAIL_HOSTNAME_MISMATCH,
    TLS_FAIL_SKE_SIGNATURE,              /* ServerKeyExchange's signature
                                          * didn't verify against the leaf
                                          * cert's key */
    TLS_FAIL_DECRYPT,                    /* a GCM tag check failed --
                                          * treated as tampering, full stop */
    TLS_FAIL_SERVER_FINISHED,            /* server's Finished verify_data
                                          * didn't match what we computed */
    TLS_FAIL_BUFFER_OVERFLOW,            /* a message or chain was bigger
                                          * than this client's fixed buffers --
                                          * refuses to overrun them rather
                                          * than silently truncate */
    TLS_FAIL_PEER_ALERT,                 /* the server sent a fatal alert;
                                          * tls_conn.alert_desc says which
                                          * (40 = handshake_failure, 70 =
                                          * protocol_version, 71 =
                                          * insufficient_security, ...) --
                                          * appended at the END of this enum
                                          * so every older reason code keeps
                                          * its number */
    TLS_FAIL_BAD_RECORD,                 /* a record header that no honest TLS 1.2 peer sends: unknown
                                          * content type, impossible version, or a length that cannot fit
                                          * the receive buffer (also appended at the end, same reason) */
    TLS_FAIL_PROTOCOL_VERSION,           /* ServerHello chose a protocol version this client never
                                          * offered (it offers TLS 1.2 and nothing else) */
    TLS_FAIL_CERT_EXTENSION,             /* a certificate in the chain has a critical extension this
                                          * client does not understand, or a keyUsage / basicConstraints
                                          * combination that does not allow its role in the chain */
    TLS_FAIL_NO_ALPN,                    /* QUIC: the server did not select the "h3" application protocol (RFC 9001 8.1) */
    TLS_FAIL_QUIC_PARAMS,                /* QUIC: the server's transport parameters are missing, malformed or contradict what we saw on the wire */
} tls_fail_reason_t;

typedef struct {
    tls_state_t state;
    tls_fail_reason_t fail_reason;

    char hostname[128];

    u8 alert_level, alert_desc;   /* the last alert record the peer sent (0/0 = none yet) */
    int peer_close_notify;        /* the peer sent close_notify: it will send no more application data,
                                   * whether or not its TCP FIN has arrived yet (some servers dawdle) */

    u8 client_random[32];
    u8 server_random[32];

    u16 cipher_suite;    /* the suite the server picked (one of TLS_SUITE_*) */
    u16 kx_curve;        /* the named group of the ephemeral key exchange (TLS_GROUP_*) */

    u8 my_private[48];   /* our ephemeral private key: 32 bytes for X25519/P-256, 48 for P-384 */
    u8 my_public[97];    /* ...and its public half: 32 bytes (X25519) or 0x04||X||Y (65/97) */
    u32 my_public_len;
    u8 peer_public[97];  /* the server's ephemeral public key, from ServerKeyExchange */
    u32 peer_public_len;

    u8 master_secret[48];

    aes128_ctx_t client_write_aes, server_write_aes;
    u8 client_write_iv[4], server_write_iv[4];   /* the GCM "salt" half of
                                                  * each direction's nonce */
    u64 client_seq, server_seq;
    int write_cipher_active, read_cipher_active;

    sha512_ctx_t transcript384; /* the same running hash, but SHA-384: the *_SHA384 suites hash the
                                 * handshake with it, and the suite isn't known until ServerHello --
                                 * after the ClientHello is already hashed -- so both are kept. */
    sha256_ctx_t transcript;   /* running hash over every handshake message,
                               * sent or received, in order -- see
                               * tls_transcript_update() */

    x509_cert_t chain[TLS_CHAIN_MAX];
    int chain_len;

    /* The three big byte buffers (raw record bytes, reassembled handshake bytes, decrypted
     * application data) are NOT members any more: they sit in the net arena (memmap.h) as
     * TLS_RX_RAW / TLS_HS_BUF / TLS_APP_RECV, which took 29KB out of .bss. Only their fill
     * levels live here. */
    u32 rx_raw_len;
    u32 hs_buf_len;
    u32 app_recv_len;

    /* A tiny xorshift-like PRNG state, seeded once by whatever entropy
     * src/net/tls/tls.h's caller provides (see tls_connect()'s seed
     * parameter) -- used only for ClientHello's client_random and our
     * ephemeral X25519 private key (this cipher suite needs no PKCS#1
     * *encryption* padding at all -- ECDHE carries the secret, not RSA).
     * Not a hardened CSPRNG -- see tls_connect()'s own comment for the
     * honest caveat on that. */
    u8 rng_state[32];   /* hash-based generator state -- see tls_rng_* */
    u32 rng_counter;

    /* ---- TLS 1.3 ---- (is13 is set by ServerHello's supported_versions; everything below is unused on a 1.2 connection) */
    u8 is13;
    u8 hs13_stage;                 /* the next handshake message we expect: 0 EncryptedExtensions, 1 Certificate, 2 CertificateVerify, 3 Finished, 4 done */
    u8 cert_req_ctx_len;           /* the server asked for a client certificate: we answer with an empty Certificate echoing this context */
    u8 got_cert_req;
    u8 cert_req_ctx[255];
    u8 c_secret[48], s_secret[48]; /* the current client / server traffic secrets (handshake ones first, then application ones, then KeyUpdate's) */
    u8 client_iv12[12], server_iv12[12];
    u8 th_pre[48];                 /* transcript hash taken BEFORE the message being dispatched was folded in (CertificateVerify and Finished need it) */

    /* HelloRetryRequest (RFC 8446 4.1.4). The first ClientHello offers P-256 and P-384 in supported_groups but sends only an x25519 share, so a
     * server that prefers (or only has) one of those answers with an HRR naming the group it wants; the second ClientHello then carries that
     * share (and the server's cookie, if it sent one). The transcript is restarted from a synthetic message_hash of the FIRST ClientHello. */
    u8 sh_seen;                    /* a real ServerHello was accepted: a second one is a protocol error */
    u8 hrr_done;                   /* an HRR was already answered: a second HRR is a protocol error */
    u8 hrr_pending;                /* tls_parse_server_hello just parsed an HRR; the dispatcher answers it */
    u16 sent_group;                /* the group of the key_share the LAST ClientHello carried */
    u16 hrr_group, hrr_suite;      /* from the HRR */
    u16 cookie_len;
    u8 cookie[TLS_COOKIE_MAX];
    u8 ch1_hash256[32], ch1_hash384[48];   /* Hash(ClientHello1) under both hashes (the suite is not known until the HRR names it) */

    /* ---- QUIC mode (src/net/quic/quic.h) ---- the handshake messages travel in CRYPTO frames instead of TLS records, the traffic secrets become
     * packet-protection keys, and the ClientHello carries ALPN "h3" plus our QUIC transport parameters. Everything else -- the key schedule,
     * the certificate chain, hostname and signature checks, Finished -- is the same code as for HTTPS. */
    u8 quic;
    u8 quic_tp_len; u8 quic_tp[120];       /* our transport parameters, built by quic.h before the ClientHello */
} tls_conn_t;

/* The one TLS connection lives on the heap (sys/boot.h boot_heap_init): 14 KB that no longer sit in .bss. `tls_conn` stays the name everything uses. */
extern tls_conn_t *tls_conn_p;
#define tls_conn (*tls_conn_p)

#define TLS_RX_RAW   ((u8 *)MW_TLS_RAW_ADDR)
#define TLS_HS_BUF   ((u8 *)MW_TLS_HS_ADDR)
#define TLS_APP_RECV ((u8 *)MW_TLS_APP_ADDR)

/* What src/net/quic/quic.h plugs in (all three are only ever called when tls_conn.quic is set): send() takes a complete handshake message and
 * puts it into CRYPTO frames (hs_level 0 = Initial, 1 = Handshake); keys(1) says the handshake secrets are in c_secret / s_secret, keys(2)
 * the 1-RTT ones; params() receives the server's transport parameters and returns 0 to refuse them. */
typedef struct {
    void (*send)(int hs_level, const u8 *msg, u32 len);
    void (*keys)(int which);
    int  (*params)(const u8 *p, u32 n);
} tls_quic_hooks_t;
extern tls_quic_hooks_t tls_quic_hooks;

/* ---- the random generator: SHA-256 over a hidden state, plus cycle-counter jitter ----
 * The original was xorshift128, whose state can be recovered from a few outputs. That was
 * fatal in exactly this design: ClientHello puts 32 bytes of that generator's output on the
 * wire in the clear (client_random), and the ephemeral private key was drawn from the very
 * next outputs -- so anyone watching the handshake could rebuild the state and compute the
 * private key. Now every output is SHA-256(state || counter): one-way, so seeing client_random
 * reveals nothing about what comes after it, and the state is re-hashed after each request so
 * an old state can't be recovered from a later one.
 *
 * What it can NOT do is create entropy that isn't there. The caller's seed (RTC + tick
 * counters) is small, so on top of it every request mixes in the CPU's time-stamp counter:
 * sampled at moments driven by network round trips (ClientHello, then again after the server's
 * flight arrives), its low bits are effectively unpredictable to a remote observer, and RDRAND
 * is mixed in too when CPUID says it exists. Honest summary: much better than before, still not
 * a certified entropy source -- a machine with neither RDRAND nor a jittery network is only as
 * strong as its clock. */
static inline void tls_rng_mix(const u8 *data, u32 len) {
    sha256_ctx_t c; sha256_init(&c);
    sha256_update(&c, tls_conn.rng_state, 32);
    sha256_update(&c, data, len);
    sha256_final(&c, tls_conn.rng_state);
}
void tls_rng_mix_hw(void);
static inline void tls_rng_seed(const u8 seed[16]) {
    for (int i = 0; i < 32; i++) tls_conn.rng_state[i] = 0;
    tls_conn.rng_counter = 0;
    tls_rng_mix(seed, 16);
    tls_rng_mix_hw();
}
void tls_rng_bytes(u8 *out, u32 len);

/* ---- TLS 1.2's PRF: P_SHA256(secret, label||seed), per RFC 5246 5 ----
 * A(0) = seed; A(i) = HMAC(secret, A(i-1))
 * P_hash = HMAC(secret, A(1)||seed) || HMAC(secret, A(2)||seed) || ...
 * truncated to out_len bytes. Every session key this connection ever
 * uses (master secret, then the whole key_block) comes out of this one
 * function, just with different (secret, label, seed, out_len). */
static inline void tls_hmac(u8 *out, const u8 *key, u32 key_len, const u8 *msg, u32 msg_len) {
    if (tls_suite_is_sha384(tls_conn.cipher_suite)) hmac_sha384(key, key_len, msg, msg_len, out);
    else hmac_sha256(key, key_len, msg, msg_len, out);
}

/* Feeds one complete handshake message's raw bytes (4-byte type+length
 * header, then body) into the running transcript hash. Called exactly
 * once per message, at the point it's sent or fully received/dispatched
 * -- see the file header for why message order here has to exactly
 * match both sides' actual send/receive order. */
static inline void tls_transcript_update(const u8 *msg, u32 msg_len) {
#ifdef TLS_DEBUG_TRANSCRIPT
    fprintf(stderr, "[transcript] type=%d len=%u bytes=", msg[0], msg_len);
    for (u32 i = 0; i < msg_len; i++) fprintf(stderr, "%02x", msg[i]);
    fprintf(stderr, "\n");
#endif
    sha256_update(&tls_conn.transcript, msg, msg_len);
    sha512_update(&tls_conn.transcript384, msg, msg_len);
}

/* Writes one TLS record: header (content type, version, length) plus
 * payload, encrypting the payload first if write_cipher_active. This is
 * the ONLY function in this file that calls tcp_send_data() -- every
 * handshake message and every byte of application data funnels through
 * here, so the encryption decision lives in exactly one place. */
int tls_write_record(u8 content_type, const u8 *plaintext, u32 len);

/* Sends one handshake message: builds the 4-byte type+length header,
 * writes header+body as one record (tls_write_record handles
 * encryption once that's active), and folds the same bytes into the
 * transcript hash. Every handshake message this client sends
 * (ClientHello, ClientKeyExchange, Finished) goes through this one
 * function so those two things can never accidentally drift apart. */
int tls_send_handshake(u8 msg_type, const u8 *body, u32 body_len);

/* Builds and sends ClientHello: version, client_random, empty session
 * ID, our one cipher suite, null compression, and the three extensions
 * a modern ECDHE_RSA handshake actually needs (SNI so the server picks
 * the right certificate; supported_groups=x25519 and
 * ec_point_formats=uncompressed so the server knows we can do the key
 * exchange we're about to demand; signature_algorithms so it knows
 * rsa_pkcs1_sha256 is an acceptable way to sign ServerKeyExchange). */
void tls_send_client_hello(void);

/* Packs the current RTC-supplied date into the same YYYYMMDDHHMMSS u64
 * format x509.h's validity fields use. Takes the fields directly
 * (rather than an rtc_time_t, so this header doesn't need to depend on
 * src/drivers/timer/rtc.h) -- kernel.c's integration code is what actually reads
 * the CMOS clock and calls this. */
static inline u64 tls_pack_datetime(u32 year, u32 month, u32 day, u32 hour, u32 minute, u32 second) {
    return (u64)year * 10000000000ull + (u64)month * 100000000ull + (u64)day * 1000000ull
         + (u64)hour * 10000ull + (u64)minute * 100ull + (u64)second;
}

/* Does the trust anchor at `der` (a DER certificate) vouch for `cert`?
 * True when the anchor's subject is cert's issuer AND its key really
 * verifies cert's signature. An anchor's OWN signature is never checked
 * (it's trusted because it's in the list, not because it says so). */
static inline int tls_anchored_by(const x509_cert_t *cert, const u8 *der, u32 der_len) {
    x509_cert_t root;
    if (!x509_parse(der, der_len, &root)) return 0;
    return x509_issuer_matches_subject(cert, &root) && x509_verify_signed_by(cert, &root);
}

static inline void tls_send_client_key_exchange(void) {
    u8 body[1 + 97];
    body[0] = (u8)tls_conn.my_public_len;
    for (u32 i = 0; i < tls_conn.my_public_len; i++) body[1 + i] = tls_conn.my_public[i];
    tls_send_handshake(TLS_HS_CLIENT_KEY_EXCHANGE, body, 1 + tls_conn.my_public_len);
}

void tls_compute_finished(u8 out[12], const char *label);

/* Called once we've received and decrypted the server's Finished
 * message: recomputes what its verify_data SHOULD be (from our own
 * accumulated transcript, which by this point includes our ClientHello
 * through our own Finished, but not yet the server's) and compares.
 * Mismatch here means either a transcript-hash bug on one side or -- the
 * entire point of this check existing -- active tampering with the
 * handshake; either way, this connection cannot be trusted and fails. */
static inline int tls_verify_server_finished(const u8 *received_verify_data, u32 len) {
    if (len != 12) return 0;
    u8 expected[12];
    tls_compute_finished(expected, "server finished");
    u8 diff = 0;
    for (int i = 0; i < 12; i++) diff |= (u8)(expected[i] ^ received_verify_data[i]);
    return diff == 0;
}

/* ============================================================
 * TLS 1.3 (RFC 8446). Chosen by the server through ServerHello's supported_versions; the TLS 1.2 code above stays as it was.
 *
 * Differences that matter here: the handshake after ServerHello is encrypted (EncryptedExtensions, Certificate,
 * CertificateVerify, Finished all travel inside AEAD records), keys come from the HKDF key schedule instead of the 1.2 PRF,
 * the server proves possession of its certificate key by signing the transcript (CertificateVerify) rather than the key
 * exchange parameters, and Finished is an HMAC over the transcript. Only the 1.3 pieces a client needs are here: x25519
 * key share, the two AES-GCM suites, no PSK / resumption / 0-RTT, no client certificates (an empty Certificate is sent if asked).
 * ============================================================ */
static inline u32 tls13_hl(void) { return tls_suite_is_sha384(tls_conn.cipher_suite) ? 48u : 32u; }

/* HKDF-Expand-Label (RFC 8446 7.1), single output block: every length asked for (key 16/32, iv 12, secrets and finished keys
 * 32/48) is at most one hash output, so HKDF-Expand is just HMAC(secret, info || 0x01). */
void tls13_expand_label(u8 *out, u32 olen, const u8 *secret, const char *label, const u8 *ctx, u32 clen);

/* the running transcript hash as of now (a snapshot: the live context keeps absorbing later messages) */
static inline void tls13_transcript_hash(u8 *out) {
    if (tls_suite_is_sha384(tls_conn.cipher_suite)) { sha512_ctx_t snap = tls_conn.transcript384; sha384_final(&snap, out); }
    else { sha256_ctx_t snap = tls_conn.transcript; sha256_final(&snap, out); }
}

static inline void tls13_install_traffic_keys(const u8 *secret, int server_side) {
    u32 klen = (u32)tls_suite_key_len(tls_conn.cipher_suite);
    u8 key[32];
    tls13_expand_label(key, klen, secret, "key", (const u8 *)"", 0);
    if (server_side) { aes_set_key(&tls_conn.server_write_aes, key, (int)klen); tls13_expand_label(tls_conn.server_iv12, 12, secret, "iv", (const u8 *)"", 0); tls_conn.server_seq = 0; }
    else { aes_set_key(&tls_conn.client_write_aes, key, (int)klen); tls13_expand_label(tls_conn.client_iv12, 12, secret, "iv", (const u8 *)"", 0); tls_conn.client_seq = 0; }
}

/* Splits TLS_HS_BUF into complete handshake messages and dispatches
 * each in order, folding received messages into the transcript hash as
 * they're consumed -- mirroring tls_send_handshake()'s hashing on the
 * send side, so both directions' messages end up hashed in true wire
 * order regardless of how tcp_poll_recv() happened to chunk the
 * underlying byte stream. */
void tls_process_handshake_buffer(u64 now_packed);

/* ---- Public API -- the only functions kernel.c (via https.h) should
 * ever call directly. Everything above this point is this file's own
 * internal machinery. ---- */

/* Starts a new TLS connection: resets all per-connection state, seeds
 * this connection's PRNG (see the caveat on tls_rng_seed()'s own
 * comment -- `entropy_seed` should be whatever this kernel's best
 * available entropy is, e.g. a mix of RTC fields and the tick counter;
 * it does not need to be, and currently cannot be, cryptographically
 * strong), and kicks off the underlying TCP connection. Call tls_poll()
 * every main-loop iteration afterward to actually drive the handshake
 * forward; nothing here blocks. */
/* Resets every per-connection field of tls_conn for a new handshake (shared by the TCP and the QUIC entry points). */
void tls_conn_reset(const char *hostname, const u8 entropy_seed[16]);

static inline void tls_connect(u32 ip, u16 port, const char *hostname, const u8 entropy_seed[16]) {
    tls_conn_reset(hostname, entropy_seed);
    tcp_connect(ip, port);
}

/* QUIC: start the handshake without TCP. quic.h calls tls_conn_reset(), fills quic_tp, then this -- the ClientHello goes out through
 * tls_quic_hooks.send() and every later message arrives through tls_process_handshake_buffer(). */
static inline void tls_quic_begin(void) {
    tls_conn.quic = 1;
    tls_conn.state = TLS_CLIENT_HELLO_SENT;
    tls_send_client_hello();
}

/* Advances the connection: checks on the underlying TCP handshake if
 * still waiting on it, otherwise drains whatever TCP bytes are
 * available into rx_raw and processes as many complete records/
 * messages as have arrived. Returns the current state, same
 * poll()-style contract as tcp_poll_retransmit()/dns_poll()/
 * http_poll() elsewhere in this stack. `now_packed` is only actually
 * used at one specific moment (right when the Certificate message
 * finishes parsing, for validity-date checking) but is threaded through
 * every call for simplicity -- reading RTC is cheap, and this avoids a
 * more complex "only pass it in sometimes" calling convention. */
tls_state_t tls_poll(u64 now_packed);

/* Sends `len` bytes of application data (an HTTP request, in this
 * client's actual use) as one or more encrypted records. Only valid
 * once TLS_ESTABLISHED. Splits into TLS_MAX_RECORD_PLAINTEXT-sized
 * chunks if necessary, though this client's own HTTP requests are
 * always far smaller than that in practice. */
int tls_send_app_data(const u8 *data, u32 len);

/* Drains up to `maxlen` bytes of decrypted application data into `out`,
 * sliding any remainder down -- identical contract to tcp_poll_recv()
 * and http.h's own response buffer draining, so https.h (the eventual
 * http.h counterpart that speaks TLS) can reuse the same polling
 * pattern http.h already established. */
static inline u16 tls_poll_recv_app_data(u8 *out, u16 maxlen) {
    u16 n = tls_conn.app_recv_len < maxlen ? (u16)tls_conn.app_recv_len : maxlen;
    for (u16 i = 0; i < n; i++) out[i] = TLS_APP_RECV[i];
    for (u32 i = n; i < tls_conn.app_recv_len; i++) TLS_APP_RECV[i - n] = TLS_APP_RECV[i];
    tls_conn.app_recv_len -= n;
    return n;
}

/* Closes the connection: sends a close_notify alert (the polite way to
 * end a TLS connection, per RFC 5246 7.2.1 -- lets the peer distinguish
 * "connection ended cleanly" from "connection was cut off mid-stream,
 * possibly by an attacker truncating the response") if we ever finished
 * the handshake, then closes the underlying TCP connection the same way
 * http.h already does via tcp_close(). */
static inline void tls_close(void) {
    if (tls_conn.write_cipher_active) {
        u8 alert[2] = { 0x01, 0x00 }; /* level=warning, description=close_notify */
        tls_write_record(TLS_CONTENT_ALERT, alert, 2);
    }
    tcp_close();
    tls_conn.state = TLS_CLOSED;
}

#endif
