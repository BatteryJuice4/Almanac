/*
 * ssh_util.c — around libssh2, for the Terminal's SSH and File Transfer's SFTP (ssh_util.h).
 * Moved out of apps/terminal/term_ssh.c (2026-12-21) when File Transfer came.
 */
#include "os/ssh_util.h"

#if PDA_HAVE_SSH
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "mbedtls/platform.h"
#include "os/fs.h"
#include "os/os.h"

#define KEY_MAX 8192

/* ---- Memory ----------------------------------------------------------------------------- */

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
static bool s_lib_ok;
static int s_h = -1;
static bool s_closing; /* freeing: the connection is treated as gone */
static uint64_t s_heard;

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

void *ssh_mem_alloc(size_t n)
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
    return ssh_mem_alloc(count);
}

static LIBSSH2_REALLOC_FUNC(ssh_realloc)
{
    (void)abstract;
    if (!ptr)
        return ssh_mem_alloc(count);
    ssh_size_t *sl = size_slot(ptr, false);
    if (!sl)
        return NULL; /* not ours to grow */
    size_t old = sl->n;
    void *q = ssh_mem_alloc(count);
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

bool ssh_mem_start(void)
{
    s_sizes = os_app_alloc(sizeof(ssh_size_t) * SIZES_MAX);
    return s_sizes != NULL;
}

/* ---- I/O -------------------------------------------------------------------------------- */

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

uint64_t ssh_heard(void)
{
    return s_heard;
}

LIBSSH2_SESSION *ssh_session_new(int h)
{
    if (!s_lib_ok) {
        if (libssh2_init(0) != 0)
            return NULL;
        s_lib_ok = true;
    }
    s_h = h;
    s_heard = hal_time_ms();
    LIBSSH2_SESSION *sess = libssh2_session_init_ex(ssh_alloc, ssh_free, ssh_realloc, NULL);
    if (!sess)
        return NULL;
    libssh2_session_callback_set2(sess, LIBSSH2_CALLBACK_SEND, (libssh2_cb_generic *)ssh_send);
    libssh2_session_callback_set2(sess, LIBSSH2_CALLBACK_RECV, (libssh2_cb_generic *)ssh_recv);
    libssh2_session_set_blocking(sess, 0);
    return sess;
}

void ssh_session_free(LIBSSH2_SESSION *sess)
{
    if (!sess)
        return;
    s_closing = true; /* libssh2 must not wait to say goodbye */
    libssh2_session_free(sess);
    s_closing = false;
}

/* ---- Host keys -------------------------------------------------------------------------- */

void ssh_b64(const uint8_t *in, int n, char *out)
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

const char *ssh_fingerprint(LIBSSH2_SESSION *sess, char fp[SSH_FP_MAX])
{
    size_t len;
    int type = -1;
    const char *key = libssh2_session_hostkey(sess, &len, &type);
    const uint8_t *hash = (const uint8_t *)libssh2_hostkey_hash(sess, LIBSSH2_HOSTKEY_HASH_SHA256);
    snprintf(fp, SSH_FP_MAX, "SHA256:");
    if (key && hash)
        ssh_b64(hash, 32, fp + 7);
    switch (type) {
    case LIBSSH2_HOSTKEY_TYPE_RSA: return "RSA";
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_256:
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_384:
    case LIBSSH2_HOSTKEY_TYPE_ECDSA_521: return "ECDSA";
    case LIBSSH2_HOSTKEY_TYPE_ED25519: return "ED25519";
    default: return "?";
    }
}

/* The line for this host in known_hosts: "host port SHA256:...". */
bool ssh_known_find(const char *host, unsigned port, char *fp, int cap)
{
    fs_reader_t r;
    if (fs_reader_open(&r, SSH_KNOWN_FILE) < 0)
        return false;
    char line[200], want[80];
    snprintf(want, sizeof(want), "%s %u ", host, port);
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

void ssh_known_save(const char *host, unsigned port, const char *fp)
{
    size_t mark = os_app_heap_mark();
    char *old = os_app_alloc(4096);
    int len = old ? fs_read_file(SSH_KNOWN_FILE, old, 4095) : -1;
    fs_mkdirs("/flash/ssh");
    fs_writer_t w;
    if (fs_writer_open(&w, SSH_KNOWN_FILE) < 0) {
        os_app_heap_release(mark);
        return;
    }
    char want[80];
    snprintf(want, sizeof(want), "%s %u ", host, port);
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

/* ---- Logging in ------------------------------------------------------------------------- */

bool ssh_offers(const char *methods, const char *m)
{
    if (!methods)
        return false;
    size_t l = strlen(m);
    for (const char *p = methods; (p = strstr(p, m)); p += l)
        if ((p == methods || p[-1] == ',') && (p[l] == 0 || p[l] == ','))
            return true;
    return false;
}

int ssh_auth_key(LIBSSH2_SESSION *sess, const char *user, const char *key_name, const char *phrase,
                 bool *missing)
{
    char path[64];
    snprintf(path, sizeof(path), SSH_KEYS_DIR "/%s", key_name);
    size_t mark = os_app_heap_mark();
    char *key = os_app_alloc(KEY_MAX);
    int len = key ? fs_read_file(path, key, KEY_MAX) : -1;
    *missing = len <= 0;
    if (len <= 0) {
        os_app_heap_release(mark);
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
    int rc = libssh2_userauth_publickey_frommemory(sess, user, strlen(user), plen > 0 ? pub : NULL,
                                                   plen > 0 ? (size_t)plen : 0, key, (size_t)len, phrase);
    memset(key, 0, (size_t)len);
    os_app_heap_release(mark);
    return rc;
}
#endif
