/*
 * term_ssh.c — the Terminal's SSH sessions (docs/terminal.md "SSH"): libssh2 1.11.1 on
 * the firmware's mbedTLS, over hal_net_* (term_net.c opens the connection and passes its
 * events here).
 *
 * libssh2 runs non-blocking: its send/recv callbacks use the connection's buffers and
 * say EAGAIN when they are full or empty, and tssh_pump() takes the session one step
 * further on every EVT_NET until it waits again. Its memory, like mbedTLS's, comes from
 * the network pool (port/rp2350/radio_net.c; sim/ssh_sim.c).
 *
 * Steps: handshake; the server's key checked against /flash/ssh/known_hosts (asked the
 * first time, a warning when it changed); log in with the host's key (/flash/ssh/keys),
 * then a password, then keyboard-interactive, whichever the server offers; a channel
 * with a VT100 terminal of the screen's size; the shell. Passwords are asked each time
 * and never kept.
 *
 * Without PDA_HAVE_SSH (a build without libssh2) the functions say SSH is missing.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/terminal/term_int.h"
#include "hal.h"

#if PDA_HAVE_SSH
#include <errno.h>

#include "libssh2.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/ecp.h"
#include "mbedtls/entropy.h"
#include "mbedtls/pk.h"
#include "mbedtls/platform.h"
#include "os/fs.h"
#include "os/os.h"

#define OUT_MAX 1024
#define KEY_MAX 8192
#define KNOWN_FILE "/flash/ssh/known_hosts"
/* Keepalives: a request every KEEPALIVE_S seconds that the server must answer, so a
 * router keeps the idle connection; nothing heard for DEAD_MS means the server or the
 * way to it is gone (OpenSSH's ServerAliveInterval 60, ServerAliveCountMax 3). */
#define KEEPALIVE_S 60
#define DEAD_MS ((uint64_t)(3 * KEEPALIVE_S + 10) * 1000)

enum {
    ST_IDLE,
    ST_HANDSHAKE,
    ST_HOSTKEY,
    ST_USER,
    ST_AUTH_LIST,
    ST_AUTH_KEY,
    ST_AUTH_PASS,
    ST_AUTH_KBD,
    ST_CHANNEL,
    ST_PTY,
    ST_SHELL,
    ST_RUN,
};

static bool s_lib_ok;
static LIBSSH2_SESSION *s_sess;
static LIBSSH2_CHANNEL *s_ch;
static int s_h = -1;
static int s_state;
static term_host_t s_host;
static char s_user[32];
static char s_pass[64];
static char *s_methods; /* from libssh2_userauth_list (the session's memory) */
static int s_tries;
static bool s_tried_key;
static bool s_asked_phrase;
static uint8_t *s_out; /* OUT_MAX keys waiting for the channel (app heap) */
static int s_out_n;
static bool s_resize;
static bool s_in_pump;
static bool s_closing; /* freeing: the connection is treated as gone */

/* ---- Memory and I/O for libssh2 ---------------------------------------------------- */

/*
 * libssh2's memory is mbedTLS's (the network pool): its mbedTLS back end frees some of
 * its own allocations with mbedtls_free() and the other way round, so the two must be
 * one allocator. The pool has no realloc, so the sizes of libssh2's blocks are kept in
 * a table (a block freed by mbedtls_free() leaves a stale entry, replaced when its
 * address comes back).
 */
#define SIZES_MAX 256
typedef struct {
    void *p;
    size_t n;
} ssh_size_t;
static ssh_size_t *s_sizes; /* SIZES_MAX, app heap */

static ssh_size_t *size_slot(void *p, bool make)
{
    if (!s_sizes)
        return NULL;
    ssh_size_t *free_slot = NULL;
    for (int i = 0; i < SIZES_MAX; i++) {
        if (s_sizes[i].p == p)
            return &s_sizes[i];
        if (!s_sizes[i].p && !free_slot)
            free_slot = &s_sizes[i];
    }
    if (make && !free_slot) /* full of stale entries: start again */
        memset(free_slot = s_sizes, 0, sizeof(ssh_size_t) * SIZES_MAX);
    return make ? free_slot : NULL;
}

static void *mem_alloc(size_t n)
{
    void *p = mbedtls_calloc(1, n ? n : 1);
    ssh_size_t *sl = p ? size_slot(p, true) : NULL;
    if (sl) {
        sl->p = p;
        sl->n = n;
    }
    return p;
}

static void mem_free(void *p)
{
    if (!p)
        return;
    ssh_size_t *sl = size_slot(p, false);
    if (sl)
        sl->p = NULL;
    mbedtls_free(p);
}

static LIBSSH2_ALLOC_FUNC(ssh_alloc)
{
    (void)abstract;
    return mem_alloc(count);
}

static LIBSSH2_REALLOC_FUNC(ssh_realloc)
{
    (void)abstract;
    if (!ptr)
        return mem_alloc(count);
    ssh_size_t *sl = size_slot(ptr, false);
    if (!sl)
        return NULL; /* not ours to grow */
    size_t old = sl->n;
    void *q = mem_alloc(count);
    if (!q)
        return NULL;
    memcpy(q, ptr, old < count ? old : count);
    mem_free(ptr);
    return q;
}

static LIBSSH2_FREE_FUNC(ssh_free)
{
    (void)abstract;
    mem_free(ptr);
}

static LIBSSH2_SEND_FUNC(ssh_send)
{
    (void)socket, (void)flags, (void)abstract;
    if (s_closing)
        return -ECONNRESET;
    int w = hal_net_write(s_h, buffer, (int)length);
    if (w < 0)
        return -ECONNRESET;
    return w ? w : -EAGAIN;
}

static uint64_t s_heard; /* when the server last sent anything (hal_time_ms) */
static void keepalive(void);

static LIBSSH2_RECV_FUNC(ssh_recv)
{
    (void)socket, (void)flags, (void)abstract;
    if (s_closing)
        return 0;
    int n = hal_net_read(s_h, buffer, (int)length);
    if (n > 0)
        s_heard = hal_time_ms();
    if (n == HAL_NET_E_CLOSED)
        return 0; /* the far end closed */
    if (n < 0)
        return -ECONNRESET;
    return n ? n : -EAGAIN;
}

/* ---- Host keys --------------------------------------------------------------------- */

static void b64(const uint8_t *in, int n, char *out) /* no padding, like OpenSSH */
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int k = 0;
    for (int i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < n)
            v |= (uint32_t)in[i + 1] << 8;
        if (i + 2 < n)
            v |= in[i + 2];
        out[k++] = t[v >> 18 & 63];
        out[k++] = t[v >> 12 & 63];
        if (i + 1 < n)
            out[k++] = t[v >> 6 & 63];
        if (i + 2 < n)
            out[k++] = t[v & 63];
    }
    out[k] = 0;
}

static const char *key_type(int type)
{
    switch (type) {
    case LIBSSH2_HOSTKEY_TYPE_RSA: return "RSA";
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_256:
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_384:
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_521: return "ECDSA";
    case LIBSSH2_HOSTKEY_TYPE_ED25519: return "ED25519";
    default: return "?";
    }
}

/* The line for this host in known_hosts: "host port SHA256:...". Returns true if found,
 * with its fingerprint in fp. */
static bool known_find(char *fp, int cap)
{
    fs_reader_t r;
    if (fs_reader_open(&r, KNOWN_FILE) < 0)
        return false;
    char line[200], want[80];
    snprintf(want, sizeof(want), "%s %u ", s_host.host, s_host.port);
    bool found = false;
    while (!found && fs_reader_line(&r, line, sizeof(line)) >= 0) {
        if (!strncmp(line, want, strlen(want))) {
            snprintf(fp, (size_t)cap, "%s", line + strlen(want));
            found = true;
        }
    }
    fs_reader_close(&r);
    return found;
}

/* Saves the host's fingerprint, replacing an old one. */
static void known_save(const char *fp)
{
    size_t mark = os_app_heap_mark();
    char *old = os_app_alloc(4096);
    int len = old ? fs_read_file(KNOWN_FILE, old, 4095) : -1;
    fs_mkdirs("/flash/ssh");
    fs_writer_t w;
    if (fs_writer_open(&w, KNOWN_FILE) < 0) {
        os_app_heap_release(mark);
        return;
    }
    char want[80];
    snprintf(want, sizeof(want), "%s %u ", s_host.host, s_host.port);
    if (len > 0) {
        old[len] = 0;
        for (char *p = old, *nl; *p; p = nl) {
            nl = strchr(p, '\n');
            nl = nl ? nl + 1 : p + strlen(p);
            if (strncmp(p, want, strlen(want)) && nl > p + 1)
                fs_writer_printf(&w, "%.*s", (int)(nl - p), p);
        }
    }
    fs_writer_printf(&w, "%s%s\n", want, fp);
    fs_writer_commit(&w);
    os_app_heap_release(mark);
}

/* Questions asked in the terminal, like OpenSSH's: the answer is typed on the line. */
enum { ASK_NONE, ASK_TRUST, ASK_USER, ASK_PASS, ASK_PHRASE };
static int s_ask;
static bool s_ask_echo;
static char s_line[64];
static int s_line_n;
static char s_fp[64]; /* the server's key fingerprint, while asking to trust it */

static void ask(int kind, const char *prompt, bool echo)
{
    term_put(prompt, (int)strlen(prompt));
    s_ask = kind;
    s_ask_echo = echo;
    s_line_n = 0;
}

/* After the handshake: compares the server's key with the saved one, or asks. */
static void check_host_key(void)
{
    size_t len;
    int type;
    const char *key = libssh2_session_hostkey(s_sess, &len, &type);
    const uint8_t *hash = (const uint8_t *)libssh2_hostkey_hash(s_sess, LIBSSH2_HOSTKEY_HASH_SHA256);
    char saved[80], t[200];
    snprintf(s_fp, sizeof(s_fp), "SHA256:");
    if (key && hash)
        b64(hash, 32, s_fp + 7);
    if (known_find(saved, sizeof(saved)) && !strcmp(saved, s_fp))
        return; /* known: on to logging in */
    if (known_find(saved, sizeof(saved))) {
        snprintf(t, sizeof(t),
                 "\r\n\033[1mWARNING: the server's key has CHANGED.\033[0m\r\n"
                 "Someone may be pretending to be %s.\r\n", s_host.host);
        term_put(t, (int)strlen(t));
        snprintf(t, sizeof(t), "Saved: %s\r\nNow:   %s %s\r\n", saved, key_type(type), s_fp);
        term_put(t, (int)strlen(t));
        ask(ASK_TRUST, "Trust the new key only if you know why it changed (yes/no)? ", true);
    } else {
        snprintf(t, sizeof(t), "First connection to %s.\r\nIts %s key: %s\r\n", s_host.host,
                 key_type(type), s_fp);
        term_put(t, (int)strlen(t));
        ask(ASK_TRUST, "Trust it (yes/no)? ", true);
    }
}

/* ---- Logging in -------------------------------------------------------------------- */

static LIBSSH2_USERAUTH_KBDINT_RESPONSE_FUNC(kbd_answer)
{
    /* Every hidden question gets the password typed before (the usual one question);
     * shown ones get the user name. */
    (void)name, (void)name_len, (void)instruction, (void)instruction_len, (void)abstract;
    for (int i = 0; i < num_prompts; i++) {
        const char *a = prompts[i].echo ? s_user : s_pass;
        size_t n = strlen(a);
        responses[i].text = mem_alloc(n + 1);
        if (responses[i].text)
            memcpy(responses[i].text, a, n + 1);
        responses[i].length = responses[i].text ? (unsigned)n : 0;
    }
}

static bool offers(const char *m)
{
    if (!s_methods)
        return false;
    size_t l = strlen(m);
    for (const char *p = s_methods; (p = strstr(p, m)); p += l)
        if ((p == s_methods || p[-1] == ',') && (p[l] == 0 || p[l] == ','))
            return true;
    return false;
}

static int s_pass_state; /* ST_AUTH_PASS or ST_AUTH_KBD, after the password is typed */

/* The next way to log in, or false when none is left. */
static bool next_auth(void)
{
    if (!s_tried_key && s_host.key[0] && offers("publickey")) {
        s_tried_key = true;
        s_state = ST_AUTH_KEY;
        return true;
    }
    s_tried_key = true;
    if (s_tries < 3 && (offers("password") || offers("keyboard-interactive"))) {
        s_tries++;
        s_pass_state = offers("password") ? ST_AUTH_PASS : ST_AUTH_KBD;
        char prompt[112];
        snprintf(prompt, sizeof(prompt), "%s@%s's password: ", s_user, s_host.host);
        ask(ASK_PASS, prompt, false);
        return true;
    }
    return false;
}

/* Tries the host's key. libssh2 return code. */
static int auth_key(void)
{
    char path[64];
    snprintf(path, sizeof(path), "/flash/ssh/keys/%s", s_host.key);
    size_t mark = os_app_heap_mark();
    char *key = os_app_alloc(KEY_MAX);
    int len = key ? fs_read_file(path, key, KEY_MAX) : -1;
    if (len <= 0) {
        os_app_heap_release(mark);
        char t[80];
        snprintf(t, sizeof(t), "[The key %s is missing.]", s_host.key);
        term_say(t);
        return LIBSSH2_ERROR_FILE;
    }
    /* The public half, "<name>.pub" (OpenSSH's one-line form): needed for ECDSA keys,
     * whose public key libssh2's mbedTLS back end cannot work out; RSA keys do without. */
    char *pub = os_app_alloc(1024);
    strncat(path, ".pub", sizeof(path) - strlen(path) - 1);
    int plen = pub ? fs_read_file(path, pub, 1023) : -1;
    if (plen > 0)
        while (plen > 0 && (pub[plen - 1] == '\n' || pub[plen - 1] == '\r' || pub[plen - 1] == ' '))
            plen--;
    int rc = libssh2_userauth_publickey_frommemory(s_sess, s_user, strlen(s_user),
                                                   plen > 0 ? pub : NULL, plen > 0 ? (size_t)plen : 0,
                                                   key, (size_t)len, s_pass);
    memset(key, 0, (size_t)len);
    os_app_heap_release(mark);
    return rc;
}

/* ---- The session ------------------------------------------------------------------- */

static void fail(const char *why)
{
    char t[160];
    char *msg = NULL;
    int n = 0;
    if (!why && s_sess) {
        libssh2_session_last_error(s_sess, &msg, &n, 0);
        snprintf(t, sizeof(t), "SSH: %.100s", msg ? msg : "error");
        why = t;
    }
    tssh_end();
    tnet_end(why);
}

/* One step. Returns 0 when it progressed, LIBSSH2_ERROR_EAGAIN when it waits for the
 * network, or another negative code (already reported) when the session is over. */
static int step(void)
{
    int rc;
    switch (s_state) {
    case ST_HANDSHAKE:
        rc = libssh2_session_handshake(s_sess, (libssh2_socket_t)s_h);
        if (rc)
            return rc;
        s_state = ST_HOSTKEY;
        return 0;
    case ST_HOSTKEY:
        check_host_key(); /* may ask */
        s_state = ST_USER;
        return 0;
    case ST_USER:
        if (!s_user[0])
            ask(ASK_USER, "login as: ", true);
        s_state = ST_AUTH_LIST;
        return 0;
    case ST_AUTH_LIST:
        s_methods = libssh2_userauth_list(s_sess, s_user, (unsigned)strlen(s_user));
        if (!s_methods) {
            if (libssh2_userauth_authenticated(s_sess)) { /* "none" was enough */
                s_state = ST_CHANNEL;
                return 0;
            }
            return libssh2_session_last_errno(s_sess);
        }
        if (!next_auth()) {
            fail("The server offers no way to log in that the Almanac has");
            return -1;
        }
        return 0;
    case ST_AUTH_KEY:
    case ST_AUTH_PASS:
    case ST_AUTH_KBD:
        if (s_state == ST_AUTH_KEY)
            rc = auth_key();
        else if (s_state == ST_AUTH_PASS)
            rc = libssh2_userauth_password(s_sess, s_user, s_pass);
        else
            rc = libssh2_userauth_keyboard_interactive(s_sess, s_user, kbd_answer);
        if (rc == LIBSSH2_ERROR_EAGAIN)
            return rc;
        if (s_state == ST_AUTH_KEY && rc == LIBSSH2_ERROR_FILE && !s_pass[0] &&
            !s_asked_phrase) {
            /* perhaps an encrypted key: ask for its passphrase once */
            s_asked_phrase = true;
            char prompt[64];
            snprintf(prompt, sizeof(prompt), "Passphrase for key %s: ", s_host.key);
            ask(ASK_PHRASE, prompt, false);
            return 0;
        }
        memset(s_pass, 0, sizeof(s_pass));
        if (rc == 0) {
            s_state = ST_CHANNEL;
            return 0;
        }
        if (s_state == ST_AUTH_KEY && rc != LIBSSH2_ERROR_AUTHENTICATION_FAILED) {
            char *msg = NULL, t[120];
            libssh2_session_last_error(s_sess, &msg, NULL, 0);
            snprintf(t, sizeof(t), "[The key could not be used: %.80s]", msg ? msg : "?");
            term_say(t);
        } else {
            term_say(s_state == ST_AUTH_KEY ? "[The server refused the key.]"
                                            : "[Wrong user name or password.]");
        }
        if (!next_auth()) {
            fail("Could not log in");
            return -1;
        }
        return 0;
    case ST_CHANNEL:
        s_ch = libssh2_channel_open_session(s_sess);
        if (!s_ch)
            return libssh2_session_last_errno(s_sess);
        s_state = ST_PTY;
        return 0;
    case ST_PTY:
        rc = libssh2_channel_request_pty_ex(s_ch, "vt100", 5, NULL, 0, term_cols(), term_rows(),
                                            0, 0);
        if (rc)
            return rc;
        s_state = ST_SHELL;
        return 0;
    case ST_SHELL:
        rc = libssh2_channel_shell(s_ch);
        if (rc)
            return rc;
        term_say("[Logged in.]");
        s_state = ST_RUN;
        libssh2_keepalive_config(s_sess, 1, KEEPALIVE_S);
        s_heard = hal_time_ms();
        return 0;
    case ST_RUN: {
        bool moved = false;
        char buf[256];
        ssize_t n;
        while ((n = libssh2_channel_read(s_ch, buf, sizeof(buf))) > 0) {
            term_put(buf, (int)n);
            moved = true;
        }
        if (n < 0 && n != LIBSSH2_ERROR_EAGAIN)
            return (int)n;
        while ((n = libssh2_channel_read_stderr(s_ch, buf, sizeof(buf))) > 0) {
            term_put(buf, (int)n);
            moved = true;
        }
        if (libssh2_channel_eof(s_ch)) {
            fail("The session ended");
            return -1;
        }
        if (s_out_n) {
            n = libssh2_channel_write(s_ch, (const char *)s_out, (size_t)s_out_n);
            if (n > 0) {
                memmove(s_out, s_out + n, (size_t)(s_out_n - n));
                s_out_n -= (int)n;
                moved = true;
            } else if (n != LIBSSH2_ERROR_EAGAIN) {
                return (int)n;
            }
        }
        if (s_resize) {
            rc = libssh2_channel_request_pty_size(s_ch, term_cols(), term_rows());
            if (rc != LIBSSH2_ERROR_EAGAIN)
                s_resize = false;
        }
        return moved ? 0 : LIBSSH2_ERROR_EAGAIN;
    }
    default: return LIBSSH2_ERROR_EAGAIN;
    }
}

void tssh_pump(void)
{
    if (!s_sess || s_in_pump)
        return;
    s_in_pump = true; /* a prompt's own event loop must not come back in here */
    for (int i = 0; i < 64 && s_sess && !s_ask; i++) {
        int rc = step();
        if (rc == 0)
            continue;
        if (rc != LIBSSH2_ERROR_EAGAIN && rc != -1 && s_sess)
            fail(NULL);
        break;
    }
    s_in_pump = false;
    keepalive();
    term_flush();
}

/* Sends a keepalive when one is due and sets the app's timer for the next one
 * (tssh_tick). Ends the session when the server has said nothing for too long. */
static void keepalive(void)
{
    if (!s_sess || s_state != ST_RUN)
        return;
    if (hal_time_ms() - s_heard > DEAD_MS) {
        fail("The server stopped answering");
        return;
    }
    int next = KEEPALIVE_S;
    if (libssh2_keepalive_send(s_sess, &next) != 0) {
        fail(NULL);
        return;
    }
    os_set_timeout((int32_t)(next > 0 ? next : 1) * 1000);
}

void tssh_tick(void)
{
    tssh_pump(); /* sends what is due, then keepalive() */
}

bool tssh_available(void)
{
    return true;
}

/* An SSH string: 4-byte length, then the bytes. */
static int put_str(uint8_t *b, const void *s, size_t n)
{
    b[0] = (uint8_t)(n >> 24), b[1] = (uint8_t)(n >> 16), b[2] = (uint8_t)(n >> 8), b[3] = (uint8_t)n;
    memcpy(b + 4, s, n);
    return 4 + (int)n;
}

int tssh_keygen(const char *comment, char *priv, int priv_cap, char *pub, int pub_cap)
{
    size_t mark = os_app_heap_mark();
    mbedtls_entropy_context *ent = os_app_alloc(sizeof(*ent));
    mbedtls_ctr_drbg_context *drbg = os_app_alloc(sizeof(*drbg));
    if (!ent || !drbg) {
        os_app_heap_release(mark);
        return -1;
    }
    mbedtls_entropy_init(ent);
    mbedtls_ctr_drbg_init(drbg);
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    static const char pers[] = "almanac-ssh-key";
    uint8_t point[65], blob[128];
    size_t plen = 0;
    int rc = mbedtls_ctr_drbg_seed(drbg, mbedtls_entropy_func, ent, (const unsigned char *)pers,
                                   sizeof(pers) - 1);
    if (!rc)
        rc = mbedtls_pk_setup(&pk, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY));
    if (!rc)
        rc = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(pk),
                                 mbedtls_ctr_drbg_random, drbg);
    if (!rc)
        rc = mbedtls_pk_write_key_pem(&pk, (unsigned char *)priv, (size_t)priv_cap);
    if (!rc)
        rc = mbedtls_ecp_write_public_key(mbedtls_pk_ec(pk), MBEDTLS_ECP_PF_UNCOMPRESSED, &plen,
                                          point, sizeof(point));
    if (!rc) {
        /* OpenSSH's line: the type, base64 of (type, curve, point), a comment */
        int n = put_str(blob, "ecdsa-sha2-nistp256", 19);
        n += put_str(blob + n, "nistp256", 8);
        n += put_str(blob + n, point, plen);
        char b[180];
        b64(blob, n, b);
        int pad = (4 - (int)strlen(b) % 4) % 4; /* authorized_keys wants padding */
        snprintf(pub, (size_t)pub_cap, "ecdsa-sha2-nistp256 %s%.*s %s\n", b, pad, "==", comment);
    }
    mbedtls_pk_free(&pk);
    mbedtls_ctr_drbg_free(drbg);
    mbedtls_entropy_free(ent);
    os_app_heap_release(mark);
    return rc ? -1 : 0;
}

void tssh_start(void)
{
    s_sizes = os_app_alloc(sizeof(ssh_size_t) * SIZES_MAX);
    s_out = os_app_alloc(OUT_MAX);
    s_sess = NULL;
    s_ch = NULL;
    s_h = -1;
    s_state = ST_IDLE;
}

int tssh_begin(int h, const term_host_t *host)
{
    if (!s_lib_ok) {
        if (libssh2_init(0) != 0)
            return -1;
        s_lib_ok = true;
    }
    s_h = h;
    s_host = *host;
    snprintf(s_user, sizeof(s_user), "%s", host->user);
    s_pass[0] = 0;
    s_methods = NULL;
    s_tries = 0;
    s_tried_key = false;
    s_asked_phrase = false;
    s_ask = ASK_NONE;
    s_out_n = 0;
    s_resize = false;
    s_sess = libssh2_session_init_ex(ssh_alloc, ssh_free, ssh_realloc, NULL);
    if (!s_sess)
        return -1;
    libssh2_session_callback_set2(s_sess, LIBSSH2_CALLBACK_SEND, (libssh2_cb_generic *)ssh_send);
    libssh2_session_callback_set2(s_sess, LIBSSH2_CALLBACK_RECV, (libssh2_cb_generic *)ssh_recv);
    libssh2_session_set_blocking(s_sess, 0);
    s_state = ST_HANDSHAKE;
    term_say("[Connected. Checking the server...]");
    tssh_pump();
    return 0;
}

/* A typed answer: on with the step that asked. */
static void answered(void)
{
    s_line[s_line_n] = 0;
    int kind = s_ask;
    s_ask = ASK_NONE;
    term_put("\r\n", 2);
    switch (kind) {
    case ASK_TRUST:
        if (strcmp(s_line, "yes")) {
            fail("The server's key was not trusted");
            return;
        }
        known_save(s_fp);
        term_say("[The key was saved.]");
        break;
    case ASK_USER:
        snprintf(s_user, sizeof(s_user), "%.31s", s_line);
        if (!s_user[0]) {
            fail("No user name");
            return;
        }
        break;
    case ASK_PASS:
    case ASK_PHRASE:
        snprintf(s_pass, sizeof(s_pass), "%s", s_line);
        if (kind == ASK_PASS)
            s_state = s_pass_state;
        break;
    default: break;
    }
    memset(s_line, 0, sizeof(s_line));
    tssh_pump();
}

void tssh_send(const char *s, int n)
{
    if (s_ask) {
        for (int i = 0; i < n && s_ask; i++) {
            char c = s[i];
            if (c == '\r' || c == '\n') {
                answered();
            } else if (c == 0x7F || c == 8) {
                if (s_line_n > 0) {
                    s_line_n--;
                    if (s_ask_echo)
                        term_put("\b \b", 3);
                }
            } else if (c == 3) { /* Ctrl+C */
                s_ask = ASK_NONE;
                fail("Cancelled");
            } else if ((unsigned char)c >= ' ' && s_line_n < (int)sizeof(s_line) - 1) {
                s_line[s_line_n++] = c;
                if (s_ask_echo)
                    term_put(&c, 1);
            }
        }
        term_flush();
        return;
    }
    if (s_state != ST_RUN || !s_out)
        return;
    if (n > OUT_MAX - s_out_n)
        n = OUT_MAX - s_out_n;
    memcpy(s_out + s_out_n, s, (size_t)n);
    s_out_n += n;
    tssh_pump();
}

void tssh_resize(int cols, int rows)
{
    (void)cols, (void)rows;
    if (s_state == ST_RUN) {
        s_resize = true;
        tssh_pump();
    }
}

void tssh_end(void)
{
    LIBSSH2_SESSION *sess = s_sess;
    s_sess = NULL;
    if (sess) {
        /* the connection is closed next: libssh2 must not wait to say goodbye */
        s_closing = true;
        libssh2_session_free(sess);
        s_closing = false;
    }
    s_ch = NULL;
    s_state = ST_IDLE;
    s_ask = ASK_NONE;
    memset(s_pass, 0, sizeof(s_pass));
    memset(s_line, 0, sizeof(s_line));
}

#else /* !PDA_HAVE_SSH */

bool tssh_available(void)
{
    return false;
}
int tssh_keygen(const char *comment, char *priv, int priv_cap, char *pub, int pub_cap)
{
    (void)comment, (void)priv, (void)priv_cap, (void)pub, (void)pub_cap;
    return -1;
}
void tssh_start(void)
{
}
int tssh_begin(int h, const term_host_t *host)
{
    (void)h, (void)host;
    return -1;
}
void tssh_pump(void)
{
}
void tssh_send(const char *s, int n)
{
    (void)s, (void)n;
}
void tssh_resize(int cols, int rows)
{
    (void)cols, (void)rows;
}
void tssh_tick(void)
{
}
void tssh_end(void)
{
}

#endif
