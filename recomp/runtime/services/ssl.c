// ssl (the system's TLS service) on Mbed TLS (third_party/mbedtls, Apache-2.0): TLS 1.2 client connections over the
// game's own host sockets (bsd_host.c). Interfaces as switchbrew documents them: ISslService
// (0 CreateContext, 5 SetInterfaceVersion), ISslContext (options, PKI imports, 2 CreateConnection) and
// ISslConnection (0 SetSocketDescriptor, 1 SetHostName, 2 SetVerifyOption, 3 SetIoMode, 8 DoHandshake,
// 9 DoHandshakeGetServerCert, 10 Read, 11 Write, 12 Pending, 13 Peek, 14 Poll, 22 SetOption, 26 SetNextAlpnProto ...).
//
// Trust is the runtime's, not the game's (runtime/net/netcfg.h): the CAs and client certificates the game imports or
// names are not used.
//   tls_trust=roots     the chain must end in a public root the runtime carries (net/roots.h: Let's Encrypt's ISRG
//                       Root X1 / X2 among them) or one the system bundle has, and match the host name. The default:
//                       OpenCourse World serves an ordinary publicly-signed certificate
//   tls_trust=any       any certificate, towards a local address or the one host ocw-config.json names
//                       (net_tls_any_allowed). Never a default: it is for a server of one's own - a self-hosted OCW
//                       on a LAN, or OCW itself under development, where no public root can vouch for the certificate
// Host name: when the game names an address (it connects by IP), the name last resolved to that address is used for
// SNI and the check instead ("rebuilt"). ALPN: only http/1.1 is offered (the game's WebSocket upgrade is HTTP/1.1).
//
// Blocking I/O waits in the socket layer with the calling thread's core free; a connection's lock is never held
// while waiting, so one thread can read while another writes.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/md.h"
#include "mbedtls/pk.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

#include "../hle.h"
#include "../ipc.h"
#include "../kernel.h"
#include "../net/netcfg.h"
#include "../game_rows.h"
#include "nexcountry.h"
#include "nextr.h"
#include "../translate.h"
#include "../settings.h"
#include "../net/roots.h"
#include "../net/nextap.h"
#include "../net/ocwproxy.h"
#include "bsd.h"

#define SSL_RESULT(d) MAKE_RESULT(123, d)
#define R_WOULD_BLOCK SSL_RESULT(204)
#define R_TIMEOUT SSL_RESULT(205)
#define R_NO_SOCKET SSL_RESULT(103)
#define R_INVALID_SOCKET SSL_RESULT(106)
#define R_VERIFY_FAILED SSL_RESULT(301)  // [?] the console's number for a certificate it does not trust
#define R_INTERNAL SSL_RESULT(999)

enum { IO_BLOCKING = 1, IO_NONBLOCKING = 2 };
enum { OPT_DO_NOT_CLOSE_SOCKET = 0, OPT_GET_SERVER_CERT_CHAIN = 1, OPT_SKIP_DEFAULT_VERIFY = 2, OPT_ENABLE_ALPN = 3 };

typedef struct { int version; int conns; } SslCtx;

typedef struct {
    pthread_mutex_t mu;
    SslCtx *ctx;
    int fd;
    BsdSock *sock;
    char host[256];        // as the game set it
    char sni[256];         // as used (rebuilt from the address when the game named one)
    uint32_t verify_opt, io_mode;
    bool opt[4];
    bool alpn_asked;
    bool ready, done, closed, ended;  // ended: the far end finished (said once)
    uint32_t verify_result;  // the last handshake's (0: trusted)
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt ca;
    uint8_t *peek;          // Peek: read ahead, served first by Read
    size_t npeek;
    bool hold;              // the tail of peek is a Mii (or an answer to be given flags) that has not all arrived: not served yet
    int ws;                 // maker flags: 0 not known yet, 1 a WebSocket (OCW's NEX), -1 something else (or given up): wire_country
    size_t ws_done;         // ... the bytes at the front of peek that are final (whole frames, flags in)
    bool ws_wait;           // ... the rest of peek is a frame or an answer that has not all arrived
    uint64_t sent, recvd;   // plaintext bytes (logs)
    // the traffic in bursts (net_burst): a stretch of game writes and server answers with no pause of BURST_GAP_MS, timed for the log
    bool b_open;
    uint64_t b_start, b_last, b_first_rx;  // (ms: SDL_GetTicks, the clock of the [vk] lines; b_first_rx 0 until the server answers)
    uint64_t b_tx, b_rx;
    int b_nw, b_nr;
    bool b_server_first;
    NexTap tap;             // what the server answers (nextap.h): the next course's id is in the answer to DataStore method 79
} SslConn;

// ---- timing of the traffic (issue #3: where do the waits between courses go?). The game's own client talks to OpenCourse World over one TLS
// connection (a WebSocket carrying PRUDP), so what can be seen here is its bursts: the game sends a request (or the server pushes), the answer
// comes, then a pause. One line per burst that moved real data or took a while, on the clock of the [vk] t= lines: when it began, how
// much went each way, how long the first answer byte took (the round trip and the server's own time) and how long until the last one (the
// download).
extern uint64_t SDL_GetTicks(void);
#define BURST_GAP_MS 400
#define BURST_LOG_BYTES 2048
#define BURST_LOG_MS 250

// (c->mu held)
static void burst_flush(SslConn *c) {
    if (!c->b_open) return;
    c->b_open = false;
    uint64_t span = c->b_last - c->b_start;
    if (c->b_tx + c->b_rx < BURST_LOG_BYTES && span < BURST_LOG_MS) return;  // (keep-alives, acknowledgements)
    if (c->b_server_first)
        LOG("[net] t=%.1f %s: the server sent %llu bytes in %d reads over %llu ms (the game wrote %llu bytes in %d writes)\n", c->b_start / 1000.0,
            c->sni[0] ? c->sni : "?", (unsigned long long)c->b_rx, c->b_nr, (unsigned long long)span, (unsigned long long)c->b_tx, c->b_nw);
    else if (c->b_first_rx)
        LOG("[net] t=%.1f %s: the game wrote %llu bytes in %d writes, the server answered %llu bytes in %d reads: first byte after %llu ms, last after %llu ms\n",
            c->b_start / 1000.0, c->sni[0] ? c->sni : "?", (unsigned long long)c->b_tx, c->b_nw, (unsigned long long)c->b_rx, c->b_nr,
            (unsigned long long)(c->b_first_rx - c->b_start), (unsigned long long)span);
    else
        LOG("[net] t=%.1f %s: the game wrote %llu bytes in %d writes over %llu ms and got no answer\n", c->b_start / 1000.0,
            c->sni[0] ? c->sni : "?", (unsigned long long)c->b_tx, c->b_nw, (unsigned long long)span);
}

// The server answered a call (nextap.h). DataStore method 79 is how the game asks for its next course: the answer names the course's data
// id, about 0.6 s before the game opens its download of it, and that download starts now instead (net/ocwproxy.h, issue #3). The id is a
// 64-bit number at byte 9 of the parameters; anything that does not look like one is left alone.
static void tap_answer(void *user, unsigned proto, unsigned method, uint32_t call, const uint8_t *p, size_t n) {
    (void)user, (void)call;
    if (proto != 0x73 || method != 79 || n < 17) return;
    uint32_t id = (uint32_t)p[9] | (uint32_t)p[10] << 8 | (uint32_t)p[11] << 16 | (uint32_t)p[12] << 24;
    uint32_t hi = (uint32_t)p[13] | (uint32_t)p[14] << 8 | (uint32_t)p[15] << 16 | (uint32_t)p[16] << 24;
    if (hi || id < 1000) return;
    ocwproxy_prefetch(id);
}

// Bytes moved just now: tx written by the game, rx read from the server (one of them)
static void net_burst(SslConn *c, size_t tx, size_t rx) {
    if (!tx && !rx) return;
    uint64_t now = SDL_GetTicks();
    pthread_mutex_lock(&c->mu);
    if (c->b_open && now - c->b_last >= BURST_GAP_MS) burst_flush(c);
    if (!c->b_open) {
        c->b_open = true, c->b_start = now, c->b_first_rx = 0, c->b_tx = c->b_rx = 0, c->b_nw = c->b_nr = 0;
        c->b_server_first = !tx;
    }
    c->b_last = now;
    if (tx) c->b_tx += tx, c->b_nw++;
    if (rx) {
        c->b_rx += rx, c->b_nr++;
        if (!c->b_first_rx && !c->b_server_first) c->b_first_rx = now;
    }
    pthread_mutex_unlock(&c->mu);
}

// ---- one random generator for every connection (Mbed TLS: not thread-safe on its own)
static pthread_mutex_t rng_lock = PTHREAD_MUTEX_INITIALIZER;
static mbedtls_entropy_context entropy;
static mbedtls_ctr_drbg_context drbg;
static bool rng_ok;

static int rng(void *p, unsigned char *out, size_t n) {
    (void)p;
    pthread_mutex_lock(&rng_lock);
    int r = mbedtls_ctr_drbg_random(&drbg, out, n);
    pthread_mutex_unlock(&rng_lock);
    return r;
}

static void rng_init(void) {
    pthread_mutex_lock(&rng_lock);
    if (!rng_ok) {
        psa_crypto_init();
        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
        static const char pers[] = "smm2recomp ssl";
        rng_ok = mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, (const unsigned char *)pers, sizeof pers) == 0;
        if (!rng_ok) LOG("[ssl] random generator failed to start\n");
    }
    pthread_mutex_unlock(&rng_lock);
}

static const char *errstr(int e) {
    static __thread char b[128];
    mbedtls_strerror(e, b, sizeof b);
    return b;
}

// A few bytes of plaintext for the log (the WebSocket upgrade, then binary frames). The plaintext has its own
// setting, off even with net_log=1: it is noisy, and the upgrade carries whatever the backend authenticates with.
// net_log_redact takes the player id and any registered secret out of the line first.
// RECOMP_NET_HEX=<file>: every TLS payload in full, as hex, appended to that file (protocol study: NEX's RMC). It holds
// the session's tokens and the player's id: a private file, never shared.
static void hex_dump(const char *dir, const SslConn *c, const uint8_t *p, size_t n) {
    static FILE *f;
    static int init;
    static pthread_mutex_t hl = PTHREAD_MUTEX_INITIALIZER;
    if (!init) { init = 1; const char *e = getenv("RECOMP_NET_HEX"); if (e && *e) f = fopen(e, "a"); }
    if (!f) return;
    pthread_mutex_lock(&hl);
    fprintf(f, "%.3f %s %s %zu ", plat_now_ns() / 1e9, c->sni[0] ? c->sni : "?", dir, n);
    for (size_t i = 0; i < n; i++) fprintf(f, "%02x", p[i]);
    fputc('\n', f);
    fflush(f);
    pthread_mutex_unlock(&hl);
}

static void log_data(const char *dir, const SslConn *c, const uint8_t *p, size_t n) {
    if (n) hex_dump(dir, c, p, n);
    if (!net_log_data() || !n) return;
    char line[200];
    size_t o = 0, show = n < 160 ? n : 160;
    for (size_t i = 0; i < show && o + 4 < sizeof line; i++) {
        uint8_t ch = p[i];
        if (ch == '\r') continue;
        line[o++] = ch == '\n' ? '|' : (ch >= 0x20 && ch < 0x7f) ? (char)ch : '.';
    }
    line[o] = 0;
    char shown[sizeof line + 16];
    net_log_redact(line, shown, sizeof shown);  // (the player id, and any registered token)
    LOG("[ssl] %s %s %zu bytes: %s%s\n", c->sni[0] ? c->sni : "?", dir, n, shown, n > show ? " ..." : "");
}

// ---- the BIO: the game's socket, non-blocking (waits happen in io_wait, outside the connection's lock)
static int bio_send(void *p, const unsigned char *b, size_t n) {
    int r = bsd_sock_send(((SslConn *)p)->sock, b, n);
    return r >= 0 ? r : r == -1 ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static int bio_recv(void *p, unsigned char *b, size_t n) {
    int r = bsd_sock_recv(((SslConn *)p)->sock, b, n);
    return r >= 0 ? r : r == -1 ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
}

static bool is_ip(const char *s) {
    unsigned a, b, c, d;
    char t;
    return sscanf(s, "%u.%u.%u.%u%c", &a, &b, &c, &d, &t) == 4;
}

// The public roots (tls_trust=roots), parsed once for the process. A parsed chain is only read during a handshake,
// so every connection can share one - and a reconnect costs nothing, where parsing the system bundle per connection
// meant several hundred certificates each time. Never freed: it lives as long as the connections that point at it.
static mbedtls_x509_crt g_roots;
static bool g_roots_ok;
static int g_nroots;

static void roots_load(void) {
    static const char *const bundles[] = {"/etc/ssl/cert.pem", "/etc/ssl/certs/ca-certificates.crt",
                                          "/etc/pki/tls/certs/ca-bundle.crt"};
    const char *from = "none";
    mbedtls_x509_crt_init(&g_roots);
    for (size_t i = 0; i < sizeof bundles / sizeof *bundles; i++)
        if (mbedtls_x509_crt_parse_file(&g_roots, bundles[i]) >= 0 && g_roots.version) {  // (a bad entry: skipped)
            from = bundles[i];
            break;
        }
    const char *pem = net_root_pems();  // (runtime/net/roots.h: always, whatever the system has)
    g_roots_ok = mbedtls_x509_crt_parse(&g_roots, (const unsigned char *)pem, strlen(pem) + 1) >= 0 || g_roots.version;
    for (const mbedtls_x509_crt *k = &g_roots; k && k->version; k = k->next) g_nroots++;
    LOG("[ssl] %d root certificates (%s plus the built-in ones), parsed once\n", g_nroots, from);
}

static const char *trust_name(NetTrust t) {
    return t == NET_TRUST_ANY ? "any certificate (a server of your own)" : "the public roots and the host name";
}

// Set Mbed TLS up for this connection under the trust policy; false = refused (logged)
static bool conn_setup(SslConn *c) {
    if (c->ready) return true;
    rng_init();
    uint32_t peer = bsd_sock_peer_ip(c->sock);
    char pa[16];
    ip_to_str(peer, pa);
    // the host name: the game's, or (an address, or none) the name last resolved to the peer
    snprintf(c->sni, sizeof c->sni, "%s", c->host);
    if (!c->sni[0] || is_ip(c->sni)) {
        char n[256];
        if (net_name_for_ip(peer, n, sizeof n)) {
            LOG("[ssl] host name %s -> %s (rebuilt from the address)\n", c->sni[0] ? c->sni : "(none)", n);
            snprintf(c->sni, sizeof c->sni, "%s", n);
        }
    }
    NetTrust trust = net_tls_trust();
    if (trust == NET_TRUST_ANY && !net_tls_any_allowed(peer)) {
        LOG("[ssl] %s (%s): \"accept any certificate\" is for local addresses and the ocw host only: refused\n",
            c->sni, pa);
        return false;
    }
    mbedtls_ssl_init(&c->ssl);
    mbedtls_ssl_config_init(&c->conf);
    mbedtls_x509_crt_init(&c->ca);
    if (mbedtls_ssl_config_defaults(&c->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)) return false;
    mbedtls_ssl_conf_rng(&c->conf, rng, NULL);
    mbedtls_ssl_conf_min_tls_version(&c->conf, MBEDTLS_SSL_VERSION_TLS1_2);
    mbedtls_ssl_conf_max_tls_version(&c->conf, MBEDTLS_SSL_VERSION_TLS1_2);
    if (trust == NET_TRUST_ANY) {
        mbedtls_ssl_conf_authmode(&c->conf, MBEDTLS_SSL_VERIFY_NONE);
    } else if (trust == NET_TRUST_ROOTS) {
        // A publicly-signed server (the ocw backend): the chain must end in a root the runtime carries
        // (runtime/net/roots.h: Let's Encrypt's ISRG Root X1 / X2 among them) or one the system bundle has, and
        // match the host name. Verification is only meaningful against a name, so without one it is refused rather
        // than quietly weakened - a server reached by address alone wants tls_trust=any set for it.
        if (!c->sni[0] || is_ip(c->sni)) {
            LOG("[ssl] %s: no host name to check a certificate against (connected by address): refused. A server of "
                "your own wants tls_trust=any.\n", pa);
            return false;
        }
        static pthread_once_t once = PTHREAD_ONCE_INIT;
        pthread_once(&once, roots_load);
        if (!g_roots_ok) {
            LOG("[ssl] %s: no root certificates to check against: refused\n", c->sni);
            return false;
        }
        mbedtls_ssl_conf_ca_chain(&c->conf, &g_roots, NULL);  // (shared: c->ca stays empty, see roots_load)
        mbedtls_ssl_conf_authmode(&c->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    }
    static const char *alpn[] = {"http/1.1", NULL};  // (HTTP/1.1 only: the WebSocket upgrade)
    if (c->alpn_asked || c->opt[OPT_ENABLE_ALPN]) mbedtls_ssl_conf_alpn_protocols(&c->conf, alpn);
    if (mbedtls_ssl_setup(&c->ssl, &c->conf)) return false;
    mbedtls_ssl_set_hostname(&c->ssl, c->sni[0] && !is_ip(c->sni) ? c->sni : NULL);
    mbedtls_ssl_set_bio(&c->ssl, c, bio_send, bio_recv, NULL);
    c->ready = true;
    LOG("[ssl] connection to %s (%s): TLS 1.2, trust: %s, verify option %#x from the game (not used)\n",
        c->sni[0] ? c->sni : "?", pa, trust_name(trust), c->verify_opt);
    return true;
}

// Run op (handshake / read / write) until it is done, waiting on the socket as the I/O mode says.
// Returns the op's value (>= 0) or a result code in *res.
typedef int (*SslOp)(SslConn *c, void *buf, size_t n);
static int op_handshake(SslConn *c, void *b, size_t n) { (void)b, (void)n; return mbedtls_ssl_handshake(&c->ssl); }
static int op_read(SslConn *c, void *b, size_t n) { return mbedtls_ssl_read(&c->ssl, b, n); }
static int op_write(SslConn *c, void *b, size_t n) { return mbedtls_ssl_write(&c->ssl, b, n); }

static int run(SslConn *c, SslOp op, void *buf, size_t n, uint32_t *res) {
    *res = 0;
    for (;;) {
        pthread_mutex_lock(&c->mu);
        int r = c->ready ? op(c, buf, n) : MBEDTLS_ERR_SSL_BAD_INPUT_DATA;
        pthread_mutex_unlock(&c->mu);
        if (r >= 0) return r;
        if (r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || r == MBEDTLS_ERR_SSL_CONN_EOF) {
            // The far end finished: a 0-byte read is how that reaches the game, as on the console. Said once per
            // connection, because "did the server hang up, or did the game stop asking?" is otherwise unanswerable
            // from a log - the read itself leaves no trace.
            if (!c->ended) {
                c->ended = true;
                NLOG("[ssl] %s: the server closed the connection (%s; %llu bytes out, %llu in)\n",
                     c->sni[0] ? c->sni : "?",
                     r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY ? "close_notify" : "the socket ended",
                     (unsigned long long)c->sent, (unsigned long long)c->recvd);
            }
            return 0;
        }
        if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) {
            if (r == MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) {
                char why[256];
                mbedtls_x509_crt_verify_info(why, sizeof why, "", mbedtls_ssl_get_verify_result(&c->ssl));
                for (char *p = why; *p; p++) if (*p == '\n') *p = ' ';
                LOG("[ssl] %s: the server's certificate is not trusted: %s\n", c->sni, why);
                c->verify_result = R_VERIFY_FAILED;
                *res = R_VERIFY_FAILED;
            } else {
                LOG("[ssl] %s: %s\n", c->sni, errstr(r));
                *res = R_INTERNAL;
            }
            return -1;
        }
        if (c->io_mode == IO_NONBLOCKING) { *res = R_WOULD_BLOCK; return -1; }
        int w = bsd_sock_wait(c->sock, r == MBEDTLS_ERR_SSL_WANT_WRITE, -1);
        if (w < 0) { *res = R_INTERNAL; return -1; }
    }
}

static void conn_free(SslConn *c) {
    pthread_mutex_lock(&c->mu);
    burst_flush(c);  // (the last burst of a connection is said when it closes)
    pthread_mutex_unlock(&c->mu);
    if (c->ready) {
        pthread_mutex_lock(&c->mu);
        if (c->done) mbedtls_ssl_close_notify(&c->ssl);
        mbedtls_ssl_free(&c->ssl);
        mbedtls_ssl_config_free(&c->conf);
        mbedtls_x509_crt_free(&c->ca);
        pthread_mutex_unlock(&c->mu);
    }
    if (c->sock) bsd_sock_unref(c->sock);
    if (c->ctx) c->ctx->conns--;
    free(c->peek);
    nextap_free(&c->tap);
    pthread_mutex_destroy(&c->mu);
    NLOG("[ssl] connection to %s closed (%llu bytes out, %llu in)\n", c->sni[0] ? c->sni : "?",
         (unsigned long long)c->sent, (unsigned long long)c->recvd);
    free(c);
}

static void conn_on_close(Service *s) { conn_free(s->state); s->state = NULL; }

static void handshake(SslConn *c, IpcReq *req, IpcResp *resp) {
    if (!c->sock) { resp->result = R_NO_SOCKET; return; }
    if (!conn_setup(c)) { resp->result = R_VERIFY_FAILED; return; }
    uint32_t res;
    uint64_t t0 = SDL_GetTicks();
    int r = run(c, op_handshake, NULL, 0, &res);
    if (r < 0) { resp->result = res; return; }
    c->done = true;
    const char *alpn = mbedtls_ssl_get_alpn_protocol(&c->ssl);
    LOG("[ssl] %s: handshake done in %llu ms (%s, %s%s%s)\n", c->sni, (unsigned long long)(SDL_GetTicks() - t0), mbedtls_ssl_get_version(&c->ssl),
        mbedtls_ssl_get_ciphersuite(&c->ssl), alpn ? ", ALPN " : "", alpn ? alpn : "");
    if (req->cmd == 9) {  // DoHandshakeGetServerCert -> buffer, u32 size, u32 count
        const mbedtls_x509_crt *crt = mbedtls_ssl_get_peer_cert(&c->ssl);
        IpcBuf *b = out_buf(req, 0);
        uint32_t size = 0, count = 0;
        if (crt && b && b->size >= crt->raw.len) memcpy((void *)(uintptr_t)b->addr, crt->raw.p, crt->raw.len), size = (uint32_t)crt->raw.len, count = 1;
        OUT(uint32_t, 0) = size, OUT(uint32_t, 4) = count;
        resp_size(resp, 8);
    }
}

// ---- usernames (Clean Usernames). A maker's name can carry characters the game's fonts draw as boxes or that break the layout: the
// console's own symbols (the private-use range, U+E000..U+F8FF, which the Switch draws as button icons) and line breaks, which
// make a name three lines tall. The names in OCW's answers are UTF-8 strings (u16 length with the NUL, the bytes, a NUL), each
// right after a maker code string; they are cleaned where the plaintext is held, before the game parses it. The length does not
// change (the packet's own lengths stay right): what is kept moves to the front and the rest of the span is spaces.
static bool username_drop(uint32_t cp) {
    return cp < 0x20 || cp == 0x7f || (cp >= 0x80 && cp < 0xa0) || cp == 0x2028 || cp == 0x2029 ||
           (cp >= 0xe000 && cp <= 0xf8ff) || cp >= 0xf0000;  // (controls, line and paragraph separators, private use)
}

static size_t username_char(const uint8_t *s, size_t len, size_t i, uint32_t *cp) {  // length of the character at i, 0 if not UTF-8
    uint8_t b = s[i];
    size_t n = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 0;
    if (!n || i + n > len) return 0;
    uint32_t c = n == 1 ? b : b & (0xffu >> (n + 1));
    for (size_t k = 1; k < n; k++) {
        if ((s[i + k] & 0xc0) != 0x80) return 0;
        c = c << 6 | (s[i + k] & 0x3f);
    }
    *cp = c;
    return n;
}

// `s`: the name's UTF-8 bytes (no NUL). Returns how many characters were taken out; a name that is not valid UTF-8 is left alone.
int username_clean(uint8_t *s, size_t len) {
    size_t kept = 0;
    int dropped = 0;
    uint32_t cp;
    for (size_t i = 0, n; i < len; i += n) {
        if (!(n = username_char(s, len, i, &cp))) return 0;
        if (username_drop(cp)) dropped++;
        else kept += n;
    }
    if (!dropped) return 0;
    size_t o = 0;
    for (size_t i = 0, n; i < len; i += n) {
        n = username_char(s, len, i, &cp);
        if (!username_drop(cp)) memmove(s + o, s + i, n), o += n;
    }
    if (!kept) s[o++] = '?';  // (nothing but symbols: not an empty name)
    memset(s + o, ' ', len - o);
    return dropped;
}

// Strip Discord Tags: a maker imported from Discord can have its old name tag's "#" or "#0" left at the end of the name ("name#0").
// That is taken off (a tag with other numbers, "#1234", is not); spaces after it (what username_clean leaves) do not count.
// `s`: the name's UTF-8 bytes (no NUL), changed in place, the length kept: the tag becomes spaces. Returns 1 if one was taken off. A
// name that would be left empty is not changed.
int username_strip_tag(uint8_t *s, size_t len) {
    size_t end = len;
    while (end && s[end - 1] == ' ') end--;
    size_t tag = end >= 1 && s[end - 1] == '#' ? 1 : end >= 2 && s[end - 2] == '#' && s[end - 1] == '0' ? 2 : 0;
    if (!tag || end == tag) return 0;
    memset(s + end - tag, ' ', tag);
    return 1;
}

// Every user record in the plaintext (a maker code string, then the name): the names are cleaned in place (symbols: Clean Usernames;
// tags: Strip Discord Tags). A record cut by the end of what has arrived is held back until the rest comes (*safe, as for the Mii below).
static int wire_clean_names(uint8_t *p, size_t n, size_t *safe, bool symbols, bool tags) {
    int cleaned = 0;
    for (size_t i = 0; i + 12 <= n; i++) {
        if (p[i] != 10 || p[i + 1] != 0 || p[i + 11] != 0) continue;
        bool code = true;
        for (size_t k = 0; k < 9 && code; k++) code = (p[i + 2 + k] >= '0' && p[i + 2 + k] <= '9') || (p[i + 2 + k] >= 'A' && p[i + 2 + k] <= 'Z');
        if (!code) continue;
        size_t j = i + 12;
        if (j + 2 > n) { if (i < *safe) *safe = i; break; }
        size_t len = (size_t)p[j] | (size_t)p[j + 1] << 8;
        if (len < 2 || len > 200) continue;
        if (j + 2 + len > n) { if (i < *safe) *safe = i; break; }
        if (p[j + 2 + len - 1] != 0) continue;
        int changed = symbols ? username_clean(p + j + 2, len - 1) != 0 : 0;
        if (tags && username_strip_tag(p + j + 2, len - 1)) changed = 1;
        if (changed) cleaned++;
        i = j + 1 + len;
    }
    return cleaned;
}

// ---- a maker's blank Mii in the server's answer (issue #13). OpenCourse World sends some makers' Miis as 88 zero bytes. In its
// answers a user record holds, in this order: the maker code (u16 length 10, nine characters, a NUL), the name (u16 length,
// the characters, a NUL), a few bytes of flags, then u16 0x58 and the 88 bytes of the Mii. Seen in a capture of a session
// (RECOMP_NET_HEX): every blank one is "58 00" followed by 88 zeros and preceded by a name string like that; a good one has
// a CharInfo there. The plaintext is held in c->peek before it is served, so a blank Mii that has arrived whole is replaced
// there (game_replace_bad_mii decides: setting, own Mii, which Mii), and the game parses a good one. One that has arrived
// in part (the answer is cut at a read) is held back until the rest comes: *safe is how many leading bytes may be served.
static bool wire_name_before(const uint8_t *p, size_t i, size_t *name_at, size_t *name_len) {
    for (size_t j = i >= 4 ? i - 4 : 0; j + 4 <= i; j--) {  // (the nearest string that ends in a NUL a few bytes before)
        size_t len = (size_t)p[j] | (size_t)p[j + 1] << 8;
        if (len >= 2 && len <= 40 && j + 2 + len <= i && i - (j + 2 + len) <= 24 && p[j + 2 + len - 1] == 0) {
            bool text = true;
            for (size_t k = 0; k + 1 < len && text; k++) text = p[j + 2 + k] >= 0x20 && p[j + 2 + k] < 0x7f;
            if (text) { *name_at = j + 2, *name_len = len - 1; return true; }
        }
        if (j == 0) break;
    }
    return false;
}

static int wire_fix_mii(uint8_t *p, size_t n, size_t *safe) {
    int fixed = 0;
    *safe = n;
    for (size_t i = 0; i + 1 < n; i++) {
        if (p[i] != 0x58 || p[i + 1] != 0) continue;
        size_t z = 0;
        while (i + 2 + z < n && z < 0x58 && p[i + 2 + z] == 0) z++;
        size_t name_at, name_len;
        if (z < 0x58 && i + 2 + z < n) continue;  // (a non-zero byte inside: a real Mii, or something else)
        if (!wire_name_before(p, i, &name_at, &name_len)) continue;
        if (z < 0x58) { *safe = i; break; }  // (the rest of it is still to come)
        char name[48], maker[12] = "";
        memcpy(name, p + name_at, name_len), name[name_len] = 0;
        size_t m = name_at - 2;  // (the maker code's string ends where the name's length starts)
        if (m >= 12 && p[m - 12] == 10 && p[m - 11] == 0 && p[m - 1] == 0) {
            bool code = true;
            for (size_t k = 0; k < 9 && code; k++) {
                uint8_t ch = p[m - 10 + k];
                code = (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z');
            }
            if (code) memcpy(maker, p + m - 10, 9), maker[9] = 0;
        }
        uint8_t mii[0x58];
        if (game_replace_bad_mii(maker, name, mii)) memcpy(p + i + 2, mii, sizeof mii), fixed++;
        i += 0x59;
    }
    return fixed;
}

// ---- the server's clock in the login answer (issue #30). The NEX login answer ends with the server's current UTC time, a
// 64-bit date (year << 26 | month << 22 | day << 17 | hour << 12 | minute << 6 | second), followed by the server's name
// (u16 length 0x14, "Super Mario Maker 2", a NUL). The game counts "now" on from that date, to give the Last played line on
// the leaderboards ("today", "N days ago", ...). OpenCourse World sends a fixed one (8 February 2023, 00:41:07 in captures of
// three sessions), so every maker's last play was "in the future" and the line stayed blank. When the date in the answer is
// more than a day away from this machine's clock it is replaced by the clock's (UTC); one that is right is left alone.
static int wire_fix_server_time(uint8_t *p, size_t n) {
    static const uint8_t name[] = {0x14, 0x00, 'S', 'u', 'p', 'e', 'r', ' ', 'M', 'a', 'r', 'i', 'o', ' ', 'M', 'a', 'k', 'e', 'r', ' ', '2', 0x00};
    int fixed = 0;
    for (size_t i = 9; i + sizeof name <= n; i++) {
        if (p[i] != name[0] || memcmp(p + i, name, sizeof name) != 0) continue;
        if (p[i - 9] != 0) continue;  // (the station URL before the date ends in a NUL)
        uint64_t v;
        memcpy(&v, p + i - 8, 8);
        unsigned year = (unsigned)(v >> 26), month = (unsigned)((v >> 22) & 15), day = (unsigned)((v >> 17) & 31);
        unsigned hour = (unsigned)((v >> 12) & 31), minute = (unsigned)((v >> 6) & 63), second = (unsigned)(v & 63);
        if (year < 1970 || year > 2200 || month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 59) continue;
        struct tm tm = {0};
        tm.tm_year = (int)year - 1900, tm.tm_mon = (int)month - 1, tm.tm_mday = (int)day;
        tm.tm_hour = (int)hour, tm.tm_min = (int)minute, tm.tm_sec = (int)second;
        time_t theirs = _mkgmtime(&tm), now = time(NULL);
        if (theirs != (time_t)-1 && difftime(now, theirs) < 86400.0 && difftime(theirs, now) < 86400.0) continue;  // (right)
        struct tm g;
        gmtime_r(&now, &g);
        uint64_t real = ((uint64_t)(g.tm_year + 1900) << 26) | ((uint64_t)(g.tm_mon + 1) << 22) | ((uint64_t)g.tm_mday << 17) |
                        ((uint64_t)g.tm_hour << 12) | ((uint64_t)g.tm_min << 6) | (uint64_t)g.tm_sec;
        memcpy(p + i - 8, &real, 8);
        fixed++;
    }
    return fixed;
}

// ---- maker flags (issue #35; nexcountry.h has what is chosen and how a country is put into an answer). OpenCourse World's NEX
// connection is a WebSocket: after the HTTP upgrade answer, the server sends frames (0x82, a length, a PRUDP Lite packet: 12 bytes of
// header with the payload size at 2 and the fragment id at 7, then the payload). An answer too big for one packet comes in several
// (fragment ids 1, 2, ... and 0 on the last), and the RMC message is the payloads one after the other. Putting a country in makes the
// message longer, so the packets that carry it are rebuilt: the same number of them, in the same places, with the same sequence
// numbers, the payload cut again into packets of the size the server used, and the sizes in the headers and the frames made right.
// An answer that does not look as expected is left as it was. peek[0 .. ws_done) is final; whole frames after that wait for the rest of
// their answer (ws_wait), which conn_read waits for before it serves any of it.
#define WS_MAX_FRAME (1u << 20)
#define WS_MAX_FRAGS 255
#define WS_MAX_MSG (1u << 20)

static int ws_frame(const uint8_t *p, size_t n, size_t *hdr, size_t *len) {  // 1 a frame header, 0 need more, -1 not one we can follow
    if (n < 2) return 0;
    size_t l = p[1] & 0x7f, h = 2;
    if (l == 126) {
        if (n < 4) return 0;
        l = (size_t)p[2] << 8 | p[3], h = 4;
    } else if (l == 127) {
        if (n < 10) return 0;
        if (p[2] | p[3] | p[4] | p[5]) return -1;
        l = (size_t)p[6] << 24 | (size_t)p[7] << 16 | (size_t)p[8] << 8 | p[9], h = 10;
    }
    if (p[1] & 0x80) h += 4;  // (a mask: the server does not send one)
    if (l > WS_MAX_FRAME) return -1;
    *hdr = h, *len = l;
    return 1;
}

// A PRUDP Lite data packet that carries payload (not an acknowledgement): `f` is the frame's payload of `n` bytes.
static bool prudp_data(const uint8_t *f, size_t n, size_t *opt, size_t *psize, unsigned *frag) {
    if (n < 12 || f[0] != 0x80) return false;
    size_t o = f[1], ps = (size_t)f[2] | (size_t)f[3] << 8;
    if (!ps || 12 + o + ps != n) return false;
    if ((f[8] & 0x0f) != 2 || ((f[8] >> 4) & 1)) return false;  // (type DATA, no ACK flag)
    *opt = o, *psize = ps, *frag = f[7];
    return true;
}

// Walks the packets of the answer that starts at `pos`. 1: whole (*end after its last frame, *nfr packets, *total payload bytes),
// 0: not all here yet, -1: not one to change.
static int ws_answer_extent(const uint8_t *p, size_t n, size_t pos, size_t *end, size_t *nfr, size_t *total) {
    size_t q = pos, count = 0, sum = 0;
    for (;;) {
        size_t h, l, opt, ps;
        unsigned frag;
        int st = ws_frame(p + q, n - q, &h, &l);
        if (st < 0) return -1;
        if (st == 0 || q + h + l > n) return 0;
        if (p[q] != 0x82 || (p[q + 1] & 0x80) || !prudp_data(p + q + h, l, &opt, &ps, &frag)) return -1;
        if (count == 0 && frag != 0 && frag != 1) return -1;
        if (count > 0 && frag != 0 && frag != (unsigned)(count + 1)) return -1;
        count++, sum += ps;
        q += h + l;
        if (count > WS_MAX_FRAGS || sum > WS_MAX_MSG) return -1;
        if (frag == 0) break;
    }
    *end = q, *nfr = count, *total = sum;
    return 1;
}

static bool wire_translate(const char *in, char *out, size_t cap, void *user) {
    (void)user;
    return translate_for_display(in, out, cap);
}

static int wire_country(SslConn *c, size_t *safe) {
    c->ws_wait = false;
    bool tr_on = g_settings.auto_translate && translate_built_in();  // (dx-27: course titles in the lists; services/nextr.h)
    if ((!g_settings.maker_flags && !tr_on) || c->ws < 0 || !c->npeek) return 0;
    static const char UP[] = "HTTP/1.1 101";
    if (c->ws == 0) {  // (the first bytes: is this a WebSocket upgrade?)
        size_t k = c->npeek < sizeof UP - 1 ? c->npeek : sizeof UP - 1;
        if (memcmp(c->peek, UP, k) != 0) { c->ws = -1; return 0; }
        if (k < sizeof UP - 1) { c->ws_wait = true; *safe = 0; return 0; }
        for (size_t i = 0; i + 4 <= c->npeek; i++) {
            if (!memcmp(c->peek + i, "\r\n\r\n", 4)) { c->ws = 1, c->ws_done = i + 4; break; }
        }
        if (c->ws != 1) { c->ws_wait = true; *safe = 0; return 0; }
    }
    int changed_total = 0;
    size_t pos = c->ws_done;
    while (pos < c->npeek) {
        uint8_t *p = c->peek;
        size_t n = c->npeek, h, l, opt, ps;
        unsigned frag;
        int st = ws_frame(p + pos, n - pos, &h, &l);
        if (st < 0) { c->ws = -1; pos = n; break; }  // (not something to follow: the rest goes as it is)
        if (st == 0 || pos + h + l > n) { c->ws_wait = true; break; }
        if (p[pos] == 0x82 && !(p[pos + 1] & 0x80) && prudp_data(p + pos + h, l, &opt, &ps, &frag) && frag <= 1) {
            size_t end, nfr, total;
            int ex = ws_answer_extent(p, n, pos, &end, &nfr, &total);
            if (ex == 0) { c->ws_wait = true; break; }
            if (ex == 1) {
                uint8_t *msg = malloc(total + 1);
                size_t maxp = 0, q = pos, w = 0;
                for (size_t i = 0; i < nfr; i++) {  // (the payloads, one after the other)
                    size_t fh, fl, fo, fp;
                    unsigned ff;
                    ws_frame(p + q, n - q, &fh, &fl);
                    prudp_data(p + q + fh, fl, &fo, &fp, &ff);
                    memcpy(msg + w, p + q + fh + 12 + fo, fp);
                    w += fp, q += fh + fl;
                    if (fp > maxp) maxp = fp;
                }
                size_t per = nfr > 1 ? maxp : (maxp > 1300 ? maxp : 1300);  // (the size the server cut its packets to)
                size_t ocap = (per * nfr > total ? per * nfr : total) + 1000 * NEXC_GROW + 16;
                uint8_t *out = malloc(ocap);
                int added = 0;
                size_t nw = 0;
                if (tr_on) {  // (a course list: its titles in the General language, marked; what the packets can carry is the limit)
                    nw = ntr_swap_in(msg, total, out, ocap, nfr == 1 ? 1 : per * (nfr - 1) + 1, per * nfr, wire_translate, NULL, &added);
                    LOG("[ssl] auto translate: a %zu-byte answer in %zu packet(s): %d title(s) translated\n", total, nfr, nw ? added : 0);
                    if (nw) added = 0;
                }
                char own[10];
                if (!nw && g_settings.maker_flags)
                    nw = nexc_swap_in(msg, total, out, total + 1000 * NEXC_GROW + 16, game_own_maker(own) ? own : NULL, g_settings.own_flag, &added);
                if (nw && nw <= per * nfr && (nfr == 1 || nw > per * (nfr - 1))) {  // (it fits the same number of packets, none empty)
                    uint8_t *nf = malloc(nw + nfr * (14 + 255) + 16);
                    size_t o = 0, off = 0;
                    q = pos;
                    for (size_t i = 0; i < nfr; i++) {  // (each packet again: its own header, its share of the new payload)
                        size_t fh, fl, fo, fp;
                        unsigned ff;
                        ws_frame(p + q, n - q, &fh, &fl);
                        prudp_data(p + q + fh, fl, &fo, &fp, &ff);
                        size_t share = i + 1 < nfr ? per : nw - off;
                        size_t flen = 12 + fo + share;
                        nf[o++] = 0x82;
                        if (flen < 126) nf[o++] = (uint8_t)flen;
                        else nf[o++] = 126, nf[o++] = (uint8_t)(flen >> 8), nf[o++] = (uint8_t)flen;
                        memcpy(nf + o, p + q + fh, 12 + fo);  // (the packet's header and options as they were ...)
                        nf[o + 2] = (uint8_t)share, nf[o + 3] = (uint8_t)(share >> 8);  // (... with the payload size made right)
                        memcpy(nf + o + 12 + fo, out + off, share);
                        o += 12 + fo + share, off += share;
                        q += fh + fl;
                    }
                    size_t old = end - pos;
                    if (o != old) {
                        uint8_t *np = realloc(c->peek, n + (o > old ? o - old : 0) + 1);
                        if (np) {
                            c->peek = np, p = np;
                            memmove(p + pos + o, p + end, n - end);
                            c->npeek = n = n - old + o;
                        } else {
                            o = 0;
                        }
                    }
                    if (o) {
                        memcpy(p + pos, nf, o);
                        changed_total += added;
                        end = pos + o;
                    }
                    free(nf);
                }
                free(msg);
                free(out);
            }
            pos = ex == 1 ? end : pos + h + l;
            if (ex == 1 && pos > c->npeek) pos = c->npeek;
            continue;
        }
        pos += h + l;
    }
    c->ws_done = pos;
    if (pos < c->npeek && c->ws_wait && pos < *safe) *safe = pos;
    return changed_total;
}

static void conn_read(SslConn *c, IpcReq *req, IpcResp *resp, bool peek) {
    IpcBuf *b = out_buf(req, 0);
    uint8_t *dst = b && b->size ? (uint8_t *)(uintptr_t)b->addr : NULL;
    size_t cap = dst ? (size_t)b->size : 0;
    OUT(uint32_t, 0) = 0;
    resp_size(resp, 4);
    if (!c->done) { resp->result = R_INTERNAL; return; }
  again:  // (repeated while all of what has arrived is held back for the rest of an answer)
    pthread_mutex_lock(&c->mu);
    size_t have = c->npeek;
    bool held = c->hold;
    bool waiting = c->ws_wait;
    pthread_mutex_unlock(&c->mu);
    if ((!have || held) && cap) {
        uint8_t *tmp = malloc(cap);
        uint32_t res;
        int r = run(c, op_read, tmp, cap, &res);
        if (held && waiting && r < 0 && res == R_WOULD_BLOCK) { free(tmp); resp->result = res; return; }  // (the rest of the answer has not come: the game asks again)
        if (held && waiting && r <= 0) c->ws = -1, c->ws_wait = false, c->hold = false;  // (the connection ended in the middle of an answer: it goes to the game as it is)
        if (r < 0 && held) r = 0, c->hold = false;  // (the connection ended with a partial one held: it goes to the game as it is)
        if (r < 0) { free(tmp); resp->result = res; return; }
        pthread_mutex_lock(&c->mu);
        c->peek = realloc(c->peek, c->npeek + (size_t)r + 1);
        memcpy(c->peek + c->npeek, tmp, (size_t)r);
        c->npeek += (size_t)r;
        pthread_mutex_unlock(&c->mu);
        free(tmp);
        if (r) log_data("->game", c, c->peek + c->npeek - r, (size_t)r), net_burst(c, 0, (size_t)r), nextap_feed(&c->tap, c->peek + c->npeek - r, (size_t)r, tap_answer, NULL);
    }
    pthread_mutex_lock(&c->mu);
    size_t safe = c->npeek;
    int flagged = wire_country(c, &safe);
    if (flagged) LOG("[ssl] maker flags: %d user record(s) in the server's answers were given a country\n", flagged);
    if (c->npeek && (g_settings.clean_usernames || g_settings.strip_discord_tags)) {
        int cleaned = wire_clean_names(c->peek, c->npeek, &safe, g_settings.clean_usernames, g_settings.strip_discord_tags);
        if (cleaned) LOG("[ssl] %d username(s) in the server's answer were cleaned (symbols, line breaks, Discord tag)\n", cleaned);
    }
    size_t mii_safe = c->npeek;
    if (c->npeek && wire_fix_mii(c->peek, c->npeek, &mii_safe)) LOG("[ssl] a blank Mii in the server's answer was replaced\n");
    if (mii_safe < safe) safe = mii_safe;
    if (c->npeek && wire_fix_server_time(c->peek, c->npeek)) LOG("[ssl] the server's clock in the login answer was wrong: replaced by this machine's\n");
    c->hold = safe < c->npeek && (safe > 0 || c->ws_wait);  // (the tail waits for the rest of a Mii or an answer; never everything of a Mii: that would stall)
    size_t avail = c->hold ? safe : c->npeek;
    size_t n = avail < cap ? avail : cap;
    if (!n && c->hold && cap) { pthread_mutex_unlock(&c->mu); goto again; }  // (nothing can be served yet: read on until the answer is whole)
    if (n) memcpy(dst, c->peek, n);
    if (!peek) {
        memmove(c->peek, c->peek + n, c->npeek - n), c->npeek -= n, c->recvd += n;
        c->ws_done = c->ws_done > n ? c->ws_done - n : 0;
    }
    pthread_mutex_unlock(&c->mu);
    OUT(uint32_t, 0) = (uint32_t)n;
}

static void conn_write(SslConn *c, IpcReq *req, IpcResp *resp) {
    IpcBuf *b = in_buf(req, 0);
    OUT(uint32_t, 0) = 0;
    resp_size(resp, 4);
    if (!c->done) { resp->result = R_INTERNAL; return; }
    if (!b || !b->size) return;
    log_data("game->", c, (const uint8_t *)(uintptr_t)b->addr, (size_t)b->size);
    if (kernel_diag("RECOMP_TRACE_UPLOAD")) {  // (diagnostics: who sends what, to find the game's profile / Mii upload)
        char tag[64];
        snprintf(tag, sizeof tag, "ssl write %llu bytes", (unsigned long long)b->size);
        kernel_log_backtrace(tag);
    }
    uint32_t res;
    int r = run(c, op_write, (void *)(uintptr_t)b->addr, (size_t)b->size, &res);
    if (r < 0) { resp->result = res; return; }
    c->sent += (uint64_t)r;
    net_burst(c, (size_t)r, 0);
    OUT(uint32_t, 0) = (uint32_t)r;
}

static void connection(Service *s, IpcReq *req, IpcResp *resp) {
    SslConn *c = s->state;
    switch (req->cmd) {
    case 0: {  // SetSocketDescriptor(fd) -> fd (-1: the connection owns it now)
        int32_t fd = IN(int32_t, 0);
        BsdSock *sock = bsd_sock_ref(fd);
        OUT(int32_t, 0) = -1;
        resp_size(resp, 4);
        if (!sock) { LOG("[ssl] SetSocketDescriptor %d: not a host socket\n", fd); resp->result = R_INVALID_SOCKET; return; }
        if (c->sock) bsd_sock_unref(c->sock);
        c->sock = sock, c->fd = fd;
        OUT(int32_t, 0) = c->opt[OPT_DO_NOT_CLOSE_SOCKET] ? fd : -1;
        NLOG("[ssl] socket %d\n", fd);
        return;
    }
    case 1: {  // SetHostName(buffer)
        IpcBuf *b = in_buf(req, 0);
        size_t n = b && b->size ? (size_t)b->size : 0;
        if (n >= sizeof c->host) n = sizeof c->host - 1;
        if (n) memcpy(c->host, (const void *)(uintptr_t)b->addr, n);
        c->host[n] = 0;
        NLOG("[ssl] host name \"%s\"\n", c->host);
        return;
    }
    case 2: c->verify_opt = IN(uint32_t, 0); return;  // SetVerifyOption (the runtime's trust policy decides)
    case 3: c->io_mode = IN(uint32_t, 0); return;     // SetIoMode
    case 4: OUT(int32_t, 0) = c->sock ? c->fd : -1; resp_size(resp, 4); return;  // GetSocketDescriptor
    case 5: {  // GetHostName -> buffer, u32 size
        IpcBuf *b = out_buf(req, 0);
        size_t n = strlen(c->host);
        if (b && b->size) memset((void *)(uintptr_t)b->addr, 0, b->size), memcpy((void *)(uintptr_t)b->addr, c->host, n < b->size ? n : (size_t)b->size - 1);
        OUT(uint32_t, 0) = (uint32_t)n;
        resp_size(resp, 4);
        return;
    }
    case 6: OUT(uint32_t, 0) = c->verify_opt; resp_size(resp, 4); return;
    case 7: OUT(uint32_t, 0) = c->io_mode; resp_size(resp, 4); return;
    case 8: case 9: handshake(c, req, resp); return;
    case 10: conn_read(c, req, resp, false); return;
    case 11: conn_write(c, req, resp); return;
    case 12: {  // Pending -> s32
        pthread_mutex_lock(&c->mu);
        size_t n = c->npeek + (c->done ? mbedtls_ssl_get_bytes_avail(&c->ssl) : 0);
        pthread_mutex_unlock(&c->mu);
        OUT(int32_t, 0) = (int32_t)n;
        resp_size(resp, 4);
        return;
    }
    case 13: conn_read(c, req, resp, true); return;  // Peek
    case 14: {  // Poll(u32 events: 1 read, 2 write, 4 except; u32 timeout ms) -> u32 events
        uint32_t ev = IN(uint32_t, 0), tmo = IN(uint32_t, 4), out = 0;
        pthread_mutex_lock(&c->mu);
        bool buffered = c->npeek || (c->done && mbedtls_ssl_get_bytes_avail(&c->ssl));
        pthread_mutex_unlock(&c->mu);
        if ((ev & 1) && buffered) out |= 1;
        if (ev & 2) out |= 2;
        if (!out && (ev & 1) && c->sock && bsd_sock_wait(c->sock, false, (int)tmo) > 0) out |= 1;
        OUT(uint32_t, 0) = out;
        resp_size(resp, 4);
        if (!out) resp->result = R_TIMEOUT;
        return;
    }
    case 15: resp->result = c->verify_result; return;  // GetVerifyCertError
    case 16: {  // GetNeededServerCertBufferSize -> u32
        pthread_mutex_lock(&c->mu);
        const mbedtls_x509_crt *crt = c->done ? mbedtls_ssl_get_peer_cert(&c->ssl) : NULL;
        OUT(uint32_t, 0) = crt ? (uint32_t)crt->raw.len : 0;
        pthread_mutex_unlock(&c->mu);
        resp_size(resp, 4);
        return;
    }
    case 17: case 19: case 20: return;  // SetSessionCacheMode, FlushSessionCache, SetRenegotiationMode
    case 18: case 21: OUT(uint32_t, 0) = 0; resp_size(resp, 4); return;  // Get{SessionCache,Renegotiation}Mode
    case 22: {  // SetOption(u8 value, u32 option)
        uint32_t o = IN(uint32_t, 4);
        if (o < 4) c->opt[o] = IN(uint8_t, 0) != 0;
        NLOG("[ssl] option %u = %u\n", o, IN(uint8_t, 0));
        return;
    }
    case 23: { uint32_t o = IN(uint32_t, 0); OUT(uint8_t, 0) = o < 4 && c->opt[o]; resp_size(resp, 1); return; }
    case 24: OUT(uint32_t, 0) = 0, OUT(uint32_t, 4) = 0; resp_size(resp, 8); return;  // GetVerifyCertErrors
    case 25: {  // GetCipherInfo(u32 version) -> {char name[64], char version[8]}
        IpcBuf *b = out_buf(req, 0);
        if (b && b->size >= 72) {
            char *o = (char *)(uintptr_t)b->addr;
            memset(o, 0, 72);
            pthread_mutex_lock(&c->mu);
            if (c->done) snprintf(o, 64, "%s", mbedtls_ssl_get_ciphersuite(&c->ssl)), snprintf(o + 64, 8, "TLSv1.2");
            pthread_mutex_unlock(&c->mu);
        }
        return;
    }
    case 26: {  // SetNextAlpnProto(buffer: length-prefixed names): only http/1.1 is ever offered
        IpcBuf *b = in_buf(req, 0);
        char names[128] = "";
        if (b && b->size) {
            const uint8_t *p = (const uint8_t *)(uintptr_t)b->addr;
            for (size_t i = 0; i < b->size && p[i] && i + 1 + p[i] <= b->size;) {
                size_t l = strlen(names);
                snprintf(names + l, sizeof names - l, "%s%.*s", l ? "," : "", p[i], (const char *)p + i + 1);
                i += 1 + p[i];
            }
        }
        c->alpn_asked = true;
        LOG("[ssl] the game asks ALPN {%s}: offering http/1.1 only\n", names);
        return;
    }
    case 27: {  // GetNextAlpnProto -> u32 state, u32 size, buffer
        pthread_mutex_lock(&c->mu);
        const char *p = c->done ? mbedtls_ssl_get_alpn_protocol(&c->ssl) : NULL;
        pthread_mutex_unlock(&c->mu);
        IpcBuf *b = out_buf(req, 0);
        uint32_t n = p ? (uint32_t)strlen(p) : 0;
        if (p && b && b->size >= n) memcpy((void *)(uintptr_t)b->addr, p, n);
        OUT(uint32_t, 0) = p ? 1 : 0, OUT(uint32_t, 4) = n;  // [?] state 1: negotiated
        resp_size(resp, 8);
        return;
    }
    default: LOG("[ssl] ISslConnection cmd %u (ok)\n", req->cmd);
    }
}

static void context(Service *s, IpcReq *req, IpcResp *resp) {
    SslCtx *x = s->state;
    static uint64_t next_id = 1;
    switch (req->cmd) {
    case 0: return;  // SetOption
    case 1: OUT(int32_t, 0) = 0; resp_size(resp, 4); return;  // GetOption
    case 2: {  // CreateConnection
        SslConn *c = calloc(1, sizeof *c);
        pthread_mutex_init(&c->mu, NULL);
        c->ctx = x, c->fd = -1, c->io_mode = IO_BLOCKING;
        x->conns++;
        Service *cs = service_new("ssl:ISslConnection", connection, c);
        cs->on_close = conn_on_close;
        ipc_return_object(resp, cs);
        return;
    }
    case 3: OUT(uint32_t, 0) = (uint32_t)x->conns; resp_size(resp, 4); return;
    case 4: case 5: case 8: case 10: case 12: {  // Import{Server,Client}Pki, RegisterInternalPki, ImportCrl, ...: an id
        NLOG("[ssl] context cmd %u: the game's own certificates are not used (runtime trust policy)\n", req->cmd);
        OUT(uint64_t, 0) = next_id++;
        resp_size(resp, 8);
        return;
    }
    default: return;  // Remove*, AddPolicyOid, ...
    }
}

static void ctx_on_close(Service *s) { free(s->state); s->state = NULL; }

SERVICE("ssl", ssl) {
    (void)s;
    switch (req->cmd) {
    case 0: {  // CreateContext(u32 ssl version, u64 pid)
        SslCtx *x = calloc(1, sizeof *x);
        x->version = IN(int32_t, 0);
        Service *cs = service_new("ssl:ISslContext", context, x);
        cs->on_close = ctx_on_close;
        ipc_return_object(resp, cs);
        NLOG("[ssl] context (version %#x)\n", x->version);
        return;
    }
    case 1: OUT(uint32_t, 0) = 0; resp_size(resp, 4); return;  // GetContextCount
    case 2: case 3: OUT(uint32_t, 0) = 0; resp_size(resp, 4); return;  // GetCertificates / GetCertificateBufSize
    case 5: return;  // SetInterfaceVersion
    default: LOG("[ssl] ISslService cmd %u (ok)\n", req->cmd);
    }
}
