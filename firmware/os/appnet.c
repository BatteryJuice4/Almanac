/*
 * appnet.c — the network for card apps (appnet.h).
 */
#include "os/appnet.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "hal.h"
#include "os/cookie.h"
#include "os/fs.h"
#include "os/gzip.h"
#include "os/http.h"
#include "os/pda_media.h"
#include "os/os.h"
#include "os/pda_rt.h"
#include "os/pkg.h"
#include "pda.h"
#include "ui/form.h"

#define TAG "appnet"

static unsigned s_requests; /* requests started since the start (appnet_requests) */

enum { K_FREE, K_REQ, K_CONN };

#define REDIRECTS_MAX 5
#define HDRS_CAP      4096 /* the answer's headers kept for pda_http_header */
#define FIRST_BODY    4096

typedef struct {
    uint8_t kind;
    uint16_t id;
    /* requests */
    bool waiting; /* no connection was free: tried again by appnet_tick */
    bool done;
    uint32_t flags;
    http_t *http;
    http_opts_t o;
    char *url;
    char *hdrs; /* "name: value\n"..., the last answer's */
    int hdrs_len;
    char *body; /* the answer's body (unpacked) */
    int32_t len;
    int16_t status, err;
    /* downloads (revision 53): the body into dl_path + ".part" */
    char *dl_path;
    int fd;
    int32_t dl_from, dl_done, dl_total;
    int8_t dl_pct;
    /* connections */
    int h;
    bool tofu, ended;
    char host[HTTP_HOST_MAX + 1];
    uint16_t port;
} slot_t;

static slot_t s_slot[PDA_NET_MAX];
static uint16_t s_gen;
static cookie_jar_t *s_jar;
static bool s_net_checked, s_net_ok; /* the running app's manifest says "net": true */

/* ---- Errors and events ------------------------------------------------------------------ */

static int16_t map_err(int e)
{
    switch (e) {
    case HAL_NET_E_NO_NET:
        return PDA_NET_E_OFFLINE;
    case HAL_NET_E_DNS:
        return PDA_NET_E_DNS;
    case HAL_NET_E_CONNECT:
    case HAL_NET_E_BUSY:
        return PDA_NET_E_CONNECT;
    case HAL_NET_E_TIMEOUT:
    case HTTP_E_TIMEOUT:
        return PDA_NET_E_TIMEOUT;
    case HAL_NET_E_TLS:
        return PDA_NET_E_TLS;
    case HAL_NET_E_CERT:
        return PDA_NET_E_CERT;
    case HAL_NET_E_CERT_NAME:
        return PDA_NET_E_CERT_NAME;
    case HAL_NET_E_CERT_DATE:
        return PDA_NET_E_CERT_DATE;
    case HAL_NET_E_CLOSED:
        return PDA_NET_E_CLOSED;
    case HAL_NET_E_MEM:
    case HTTP_E_MEM:
        return PDA_NET_E_NOMEM;
    case HTTP_E_TOO_BIG:
        return PDA_NET_E_TOO_BIG;
    case HTTP_E_REDIRECTS:
        return PDA_NET_E_REDIRECTS;
    default:
        return PDA_NET_E_PROTOCOL;
    }
}

static void post(const slot_t *s, int what, int value)
{
    evt_t e;
    memset(&e, 0, sizeof(e));
    e.type = EVT_APPNET;
    e.ctl.id = s->id;
    e.ctl.value = (int16_t)value;
    e.ctl.col = (int16_t)what;
    evt_post(&e);
}

static slot_t *find(int id, int kind)
{
    if (id < 1) {
        return NULL;
    }
    slot_t *s = &s_slot[(id - 1) % PDA_NET_MAX];
    return s->kind == kind && s->id == id ? s : NULL;
}

static slot_t *take(int kind)
{
    for (int i = 0; i < PDA_NET_MAX; i++) {
        if (s_slot[i].kind == K_FREE) {
            slot_t *s = &s_slot[i];
            memset(s, 0, sizeof(*s));
            s_gen = (uint16_t)((s_gen + 1) % (30000 / PDA_NET_MAX));
            s->kind = (uint8_t)kind;
            s->id = (uint16_t)(i + 1 + PDA_NET_MAX * s_gen);
            s->h = -1;
            return s;
        }
    }
    return NULL;
}

bool appnet_live(uint16_t id)
{
    return find(id, K_REQ) || find(id, K_CONN);
}

/* ---- The user's answers and remembered certificates ------------------------------------- */

/* A small text file of "key value" lines, read and written a line at a time. */
#define KV_LINE 160

/* The value for key into out, or false. */
bool appnet_kv_get(const char *path, const char *key, char *out, int cap)
{
    fs_reader_t rd;
    if (fs_reader_open(&rd, path) < 0) {
        return false;
    }
    char line[KV_LINE];
    size_t kn = strlen(key);
    bool found = false;
    while (!found && fs_reader_line(&rd, line, sizeof(line)) >= 0) {
        if (!strncmp(line, key, kn) && line[kn] == ' ') {
            snprintf(out, (size_t)cap, "%s", line + kn + 1);
            found = true;
        }
    }
    fs_reader_close(&rd);
    return found;
}

/* Sets (value != NULL) or removes key; the newest line last, at most `max` lines. */
void appnet_kv_put(const char *path, const char *key, const char *value, int max)
{
    fs_reader_t rd;
    char line[KV_LINE];
    size_t kn = strlen(key);
    int others = 0;
    if (fs_reader_open(&rd, path) >= 0) {
        while (fs_reader_line(&rd, line, sizeof(line)) >= 0) {
            others += line[0] && !(!strncmp(line, key, kn) && line[kn] == ' ');
        }
        fs_reader_close(&rd);
    }
    int skip = value && others >= max ? others - max + 1 : 0; /* the oldest go */
    fs_writer_t w;
    if (fs_writer_open(&w, path) < 0) {
        LOG_W(TAG, "%s: could not save", path);
        return;
    }
    if (fs_reader_open(&rd, path) >= 0) {
        while (fs_reader_line(&rd, line, sizeof(line)) >= 0) {
            if (!line[0] || (!strncmp(line, key, kn) && line[kn] == ' ')) {
                continue;
            }
            if (skip > 0) {
                skip--;
                continue;
            }
            fs_writer_printf(&w, "%s\n", line);
        }
        fs_reader_close(&rd);
    }
    if (value) {
        fs_writer_printf(&w, "%s %s\n", key, value);
    }
    if (fs_writer_commit(&w) < 0) {
        LOG_W(TAG, "%s: could not save", path);
    }
}

int appnet_perm(const char *id)
{
    char v[4];
    return appnet_kv_get(APPNET_PERM_FILE, id, v, sizeof(v)) ? v[0] == '1' : -1;
}

void appnet_set_perm(const char *id, int allowed)
{
    appnet_kv_put(APPNET_PERM_FILE, id, allowed < 0 ? NULL : allowed ? "1" : "0", 1000);
}

static void tofu_key(const char *host, uint16_t port, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s:%u", host, (unsigned)port);
    for (char *c = out; *c; c++) {
        *c = (char)tolower((unsigned char)*c);
    }
}

int appnet_tofu_check(const char *host, uint16_t port, const uint8_t hash[32], bool trusted)
{
    char key[HTTP_HOST_MAX + 8], hex[65], kept[80];
    tofu_key(host, port, key, sizeof(key));
    for (int i = 0; i < 32; i++) {
        snprintf(hex + 2 * i, 3, "%02x", hash[i]);
    }
    bool have = appnet_kv_get(APPNET_TOFU_FILE, key, kept, sizeof(kept));
    if (have && !strcmp(kept, hex)) {
        return 0;
    }
    if (have && !trusted) {
        LOG_W(TAG, "%s: its certificate changed", key);
        return PDA_NET_E_CERT_CHANGED;
    }
    appnet_kv_put(APPNET_TOFU_FILE, key, hex, APPNET_TOFU_MAX);
    LOG_I(TAG, "%s: certificate %s (%s)", key, have ? "replaced" : "kept",
          trusted ? "from a trusted authority" : "trusted on first use");
    return 0;
}

int appnet_tofu_forget(const char *host, uint16_t port)
{
    char key[HTTP_HOST_MAX + 8], kept[80];
    tofu_key(host, port, key, sizeof(key));
    if (!appnet_kv_get(APPNET_TOFU_FILE, key, kept, sizeof(kept))) {
        return PDA_E_NOENT;
    }
    appnet_kv_put(APPNET_TOFU_FILE, key, NULL, APPNET_TOFU_MAX);
    return 0;
}

/* May the running app go online? Asks the user the first time. 0 or PDA_E_DENIED. */
static int allowed(void)
{
    const char *id = pda_rt_id();
    if (!id[0]) {
        return PDA_E_DENIED;
    }
    char dir[HAL_FS_PATH_MAX];
    pkg_info_t info;
    if (!s_net_checked) {
        s_net_checked = true;
        if (pda_rt_package_dir()[0]) {
            snprintf(dir, sizeof(dir), "%s", pda_rt_package_dir());
        } else {
            pkg_dir(id, dir, sizeof(dir));
        }
        s_net_ok = pkg_read_manifest(dir, id, &info) && info.net;
        if (!s_net_ok) {
            LOG_W(TAG, "%s: no \"net\": true in its manifest, so no network", id);
        }
    }
    if (!s_net_ok) {
        return PDA_E_DENIED;
    }
    int v = appnet_perm(id);
    if (v < 0) {
        if (os_background()) {
            return PDA_E_DENIED;
        }
        const pkg_t *p = pkg_find(id);
        char msg[200];
        snprintf(msg, sizeof(msg),
                 "Let %s use the network? It could send and receive information over the "
                 "internet. You can change this in the app's Info.",
                 p && p->info.name[0] ? p->info.name : id);
        v = ui_alert(UI_ALERT_CONFIRM, "Network", msg, "Allow|Don't Allow") == 0;
        appnet_set_perm(id, v);
        LOG_I(TAG, "%s: network %s by the user", id, v ? "allowed" : "refused");
    }
    return v ? 0 : PDA_E_DENIED;
}

/* ---- Cookies ---------------------------------------------------------------------------- */

static void cookie_path(char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s/%s", pda_rt_data_dir(), APPNET_COOKIES);
}

static cookie_jar_t *jar(void)
{
    if (!s_jar) {
        s_jar = pda_malloc(sizeof(cookie_jar_t));
        if (!s_jar) {
            return NULL;
        }
        memset(s_jar, 0, sizeof(*s_jar));
        char path[HAL_FS_PATH_MAX];
        cookie_path(path, sizeof(path));
        char *text = pda_malloc(COOKIE_MAX * (COOKIE_VALUE_MAX + 200));
        int n = text ? fs_read_file(path, text, COOKIE_MAX * (COOKIE_VALUE_MAX + 200) - 1) : -1;
        if (n > 0) {
            text[n] = '\0';
            cookie_load(s_jar, text, hal_rtc_get());
        }
        pda_free(text);
    }
    return s_jar;
}

static void save_cookies(void)
{
    if (!s_jar || !s_jar->changed) {
        return;
    }
    int cap = COOKIE_MAX * (COOKIE_VALUE_MAX + 200);
    char *text = pda_malloc((size_t)cap);
    if (!text) {
        return;
    }
    int n = cookie_save(s_jar, hal_rtc_get(), text, cap);
    char path[HAL_FS_PATH_MAX];
    cookie_path(path, sizeof(path));
    fs_mkdirs(pda_rt_data_dir());
    if (n == 0) {
        hal_fs_remove(path);
    } else if (fs_write_file(path, text, n) < 0) {
        LOG_W(TAG, "%s: could not save", path);
    }
    pda_free(text);
    s_jar->changed = false;
}

static int send_cookies(void *ctx, const http_t *r, char *out, int cap)
{
    slot_t *s = ctx;
    cookie_jar_t *j = (s->flags & PDA_HTTP_F_NO_COOKIES) ? NULL : jar();
    return j ? cookie_header(j, r->tls, r->host, r->path, hal_rtc_get(), out, cap) : 0;
}

/* ---- Requests --------------------------------------------------------------------------- */

static void on_header(void *ctx, const http_t *r, const char *name, const char *value)
{
    slot_t *s = ctx;
    if (!name) {
        s->hdrs_len = 0; /* a new answer (after a redirect) */
        return;
    }
    if (!strcasecmp(name, "Set-Cookie") && !(s->flags & PDA_HTTP_F_NO_COOKIES) && jar()) {
        cookie_set(s_jar, r->tls, r->host, r->path, value, hal_rtc_get());
    }
    if (!s->hdrs) {
        s->hdrs = pda_malloc(HDRS_CAP);
        if (!s->hdrs) {
            return;
        }
    }
    int n =
        snprintf(s->hdrs + s->hdrs_len, (size_t)(HDRS_CAP - s->hdrs_len), "%s: %s\n", name, value);
    if (n > 0 && s->hdrs_len + n < HDRS_CAP) {
        s->hdrs_len += n;
    } else {
        s->hdrs[s->hdrs_len] = '\0'; /* no room: left out */
    }
}

static char *grow(void *ctx, char *old, int len, int need, int *cap)
{
    int c = *cap > 0 ? *cap : FIRST_BODY;
    slot_t *s = ctx;
    c = s->http->cap > c ? s->http->cap : c;
    while (c < need) {
        c *= 2;
    }
    int32_t most = s->o.limit + 1;
    c = c > most ? (most > need ? most : need) : c;
    char *b = pda_realloc(old, (size_t)c);
    if (b) {
        *cap = c;
    }
    return b;
}

typedef struct {
    char *buf;
    int32_t len, cap, limit;
} out_t;

static int gz_out(void *ctx, const uint8_t *d, int n)
{
    out_t *o = ctx;
    if (o->len + n > o->limit) {
        return -1;
    }
    if (o->len + n + 1 > o->cap) {
        int32_t c = o->cap * 2;
        while (c < o->len + n + 1) {
            c *= 2;
        }
        c = c > o->limit + 1 ? o->limit + 1 : c;
        char *b = pda_realloc(o->buf, (size_t)c);
        if (!b) {
            return -2;
        }
        o->buf = b;
        o->cap = c;
    }
    memcpy(o->buf + o->len, d, (size_t)n);
    o->len += n;
    o->buf[o->len] = '\0';
    return 0;
}

/* The body came gzipped: unpacked in place of it. 0 or a PDA_NET_E_*. */
static int16_t gunzip(slot_t *s)
{
    inflate_t *z = pda_malloc(sizeof(inflate_t));
    out_t o = {pda_malloc(FIRST_BODY), 0, FIRST_BODY, s->o.limit};
    if (!z || !o.buf) {
        pda_free(z);
        pda_free(o.buf);
        return PDA_NET_E_NOMEM;
    }
    o.buf[0] = '\0';
    int r = gzip_unpack((const uint8_t *)s->body, s->len, z, gz_out, &o);
    pda_free(z);
    if (r != GZIP_OK) {
        pda_free(o.buf);
        return r == GZIP_ESTOP && o.len + 1 >= o.limit ? PDA_NET_E_TOO_BIG
               : r == GZIP_ESTOP                       ? PDA_NET_E_NOMEM
                                                       : PDA_NET_E_PROTOCOL;
    }
    pda_free(s->body);
    s->body = o.buf;
    s->len = o.len;
    return 0;
}

/* What the request no longer needs once it is done. */
static void drop_request_parts(slot_t *s)
{
    pda_free(s->o.req_buf);
    pda_free((void *)s->o.headers);
    pda_free((void *)s->o.body);
    s->o.req_buf = NULL;
    s->o.headers = NULL;
    s->o.body = NULL;
}

static void part_path(const slot_t *s, char *out, int cap)
{
    snprintf(out, (size_t)cap, "%s.part", s->dl_path);
}

/* A download's end: the ".part" becomes the file, or stays for another try. */
static void download_done(slot_t *s)
{
    http_t *r = s->http;
    if (s->fd >= 0) {
        if (hal_fs_close(s->fd) < 0 && !r->err) {
            r->err = HTTP_E_MEM;
        }
        s->fd = -1;
    }
    char part[HAL_FS_PATH_MAX];
    part_path(s, part, sizeof(part));
    if (!r->err && (r->status == 200 || r->status == 206)) {
        hal_fs_remove(s->dl_path);
        if (hal_fs_rename(part, s->dl_path) < 0) {
            r->err = HTTP_E_MEM;
        }
    } else if (!r->err && r->status >= 400) {
        hal_fs_remove(part); /* nothing to go on with */
    }
    pda_free(r->body);
    r->body = NULL;
    r->len = s->dl_done;
}

static void finished(slot_t *s)
{
    http_t *r = s->http;
    if (s->dl_path) {
        download_done(s);
    }
    s->done = true;
    s->body = r->body;
    s->len = r->len;
    if (r->err) {
        s->err = map_err(r->err);
        s->status = 0;
    } else {
        s->status = (int16_t)r->status;
        if (!strcasecmp(r->content_encoding, "gzip") && !(s->flags & PDA_HTTP_F_RAW) &&
            s->len > 0) {
            s->err = gunzip(s);
            if (s->err) {
                s->status = 0;
            }
        }
    }
    r->body = NULL;
    drop_request_parts(s);
    char url[HTTP_URL_MAX];
    http_url(r, url, sizeof(url));
    LOG_I(TAG, "%s: %d (%ld bytes)", url, s->err ? s->err : s->status, (long)s->len);
    post(s, PDA_NET_DONE, s->err ? s->err : s->status);
}

static int dl_sink(void *ctx, const char *data, int n)
{
    slot_t *s = ctx;
    http_t *r = s->http;
    if (r->status != 200 && r->status != 206) {
        return 0; /* a redirect's or an error's body */
    }
    if (s->fd < 0) {
        char part[HAL_FS_PATH_MAX];
        part_path(s, part, sizeof(part));
        bool more = r->status == 206 && s->dl_from > 0;
        if (!more) {
            s->dl_from = 0; /* the server sent it all again */
        }
        s->fd = hal_fs_open(part, HAL_FS_WRITE | (more ? HAL_FS_APPEND : 0u));
        if (s->fd < 0) {
            return -1;
        }
        s->dl_total = r->content_length >= 0 ? s->dl_from + r->content_length : -1;
        s->dl_done = s->dl_from;
    }
    if (hal_fs_write(s->fd, data, n) != n) {
        return -1;
    }
    s->dl_done += n;
    int pct = s->dl_total > 0 ? (int)((int64_t)s->dl_done * 100 / s->dl_total) : -1;
    if (pct != s->dl_pct || (pct < 0 && (s->dl_done & ~0x3FFFF) != ((s->dl_done - n) & ~0x3FFFF))) {
        s->dl_pct = (int8_t)pct;
        post(s, PDA_NET_PROGRESS, pct);
    }
    return 0;
}

static void begin(slot_t *s)
{
    s->waiting = false;
    if (!http_request(s->http, s->url, &s->o)) {
        if (s->http->err == HAL_NET_E_BUSY) {
            s->waiting = true; /* tried again by appnet_tick */
            return;
        }
        finished(s);
    }
}

int appnet_headers(const char *in, char *out, int cap)
{
    static const char *const ours[] = {"Host", "Content-Length", "Connection", "Transfer-Encoding",
                                       "Cookie"};
    int o = 0;
    for (const char *l = in; l && *l;) {
        const char *end = strchr(l, '\n');
        int ln = end ? (int)(end - l) : (int)strlen(l);
        if (ln > 0 && l[ln - 1] == '\r') {
            ln--;
        }
        if (ln > 0) {
            int nn = 0;
            while (nn < ln && (isalnum((unsigned char)l[nn]) || strchr("-_!#$%&'*+.^`|~", l[nn]))) {
                nn++;
            }
            if (nn == 0 || nn >= ln || l[nn] != ':') {
                return -1;
            }
            for (int i = nn + 1; i < ln; i++) {
                if ((unsigned char)l[i] < ' ' && l[i] != '\t') {
                    return -1;
                }
            }
            for (size_t k = 0; k < sizeof(ours) / sizeof(ours[0]); k++) {
                if ((int)strlen(ours[k]) == nn && !strncasecmp(l, ours[k], (size_t)nn)) {
                    return -1;
                }
            }
            if (o + ln + 3 > cap) {
                return -1;
            }
            memcpy(out + o, l, (size_t)ln);
            o += ln;
            out[o++] = '\r';
            out[o++] = '\n';
        }
        l = end ? end + 1 : NULL;
    }
    if (o < cap) {
        out[o] = '\0';
    }
    return o;
}

static bool method_ok(const char *m)
{
    int n = 0;
    while (m[n] >= 'A' && m[n] <= 'Z') {
        n++;
    }
    return n > 0 && n < 16 && m[n] == '\0' && strcmp(m, "CONNECT") != 0;
}

static int request(const pda_http_request_t *req, const char *dl_path, uint32_t dl_flags);

unsigned appnet_requests(void)
{
    return s_requests;
}

int pda_http_request(const pda_http_request_t *req)
{
    return request(req, NULL, 0);
}

int pda_http_download(const pda_http_request_t *req, int kind, const char *name, uint32_t flags)
{
    char path[HAL_FS_PATH_MAX];
    if (!req || (flags & ~(uint32_t)PDA_DOWNLOAD_F_RESUME) ||
        pda_media_path(kind, name, path, (int)sizeof(path) - 8) < 0) {
        return PDA_E_INVAL;
    }
    if (kind != 0 && !hal_fs_mounted("/sd")) {
        return PDA_E_NOENT;
    }
    char *slash = strrchr(path, '/');
    if (slash) { /* its folders */
        *slash = '\0';
        fs_mkdirs(path);
        *slash = '/';
    }
    return request(req, path, flags);
}

int pda_http_progress(int id, int32_t *done, int32_t *total)
{
    slot_t *s = find(id, K_REQ);
    if (!s || !s->dl_path) {
        return PDA_E_INVAL;
    }
    if (done) {
        *done = s->dl_done;
    }
    if (total) {
        *total = s->dl_total;
    }
    return PDA_OK;
}

static int request(const pda_http_request_t *req, const char *dl_path, uint32_t dl_flags)
{
    if (!req || !req->url) {
        return PDA_E_INVAL;
    }
    bool tls;
    uint16_t port;
    char host[HTTP_HOST_MAX + 1];
    char path[HTTP_PATH_MAX + 1];
    if (strlen(req->url) >= PDA_URL_MAX ||
        !http_parse_url(req->url, &tls, host, sizeof(host), &port, path, sizeof(path)) ||
        (req->method && !method_ok(req->method)) || req->body_len < 0 ||
        req->body_len > PDA_HTTP_SEND_MAX || (req->body_len > 0 && !req->body) ||
        (!dl_path && (req->max_bytes < 0 || req->max_bytes > PDA_HTTP_BODY_MAX)) ||
        (req->headers && strlen(req->headers) > PDA_HTTP_HEADERS_MAX)) {
        return PDA_E_INVAL;
    }
    char *hdrs = NULL;
    int32_t from = 0;
    if (dl_path && (dl_flags & PDA_DOWNLOAD_F_RESUME)) {
        char part[HAL_FS_PATH_MAX];
        hal_fs_entry_t e;
        snprintf(part, sizeof(part), "%s.part", dl_path);
        if (hal_fs_stat(part, &e) == 0 && !e.is_dir && e.size > 0 && e.size < 0x7FFFFFFFu) {
            from = (int32_t)e.size;
        }
    }
    if ((req->headers && req->headers[0]) || from > 0) {
        hdrs = pda_malloc(PDA_HTTP_HEADERS_MAX + 256);
        if (!hdrs) {
            return PDA_E_NOMEM;
        }
        int hn = 0;
        hdrs[0] = '\0';
        if (req->headers && req->headers[0] &&
            (hn = appnet_headers(req->headers, hdrs, PDA_HTTP_HEADERS_MAX + 256)) < 0) {
            pda_free(hdrs);
            return PDA_E_INVAL;
        }
        if (from > 0) {
            snprintf(hdrs + strlen(hdrs), 64, "Range: bytes=%ld-\r\n", (long)from);
        }
    }
    int ok = allowed();
    if (ok < 0) {
        pda_free(hdrs);
        return ok;
    }
    slot_t *s = take(K_REQ);
    if (!s) {
        pda_free(hdrs);
        return PDA_E_LIMIT;
    }
    s->flags = req->flags;
    s->fd = -1;
    s->dl_from = from;
    s->dl_total = -1;
    s->dl_pct = -2;
    if (dl_path) {
        s->dl_path = pda_malloc(strlen(dl_path) + 1);
        if (!s->dl_path) {
            pda_free(hdrs);
            s->kind = K_FREE;
            return PDA_E_NOMEM;
        }
        strcpy(s->dl_path, dl_path);
    }
    s->http = pda_malloc(sizeof(http_t));
    s->url = pda_malloc(strlen(req->url) + 1);
    int req_cap = (hdrs ? (int)strlen(hdrs) : 0) + HTTP_PATH_MAX + 2048;
    s->o.req_buf = pda_malloc((size_t)req_cap);
    s->o.buf = pda_malloc(FIRST_BODY);
    void *body = req->body_len > 0 ? pda_malloc((size_t)req->body_len) : NULL;
    if (!s->http || !s->url || !s->o.req_buf || !s->o.buf || (req->body_len > 0 && !body)) {
        pda_free(body);
        pda_free(hdrs);
        drop_request_parts(s);
        pda_free(s->o.buf);
        pda_free(s->url);
        pda_free(s->http);
        pda_free(s->dl_path);
        s->dl_path = NULL;
        s->kind = K_FREE;
        return PDA_E_NOMEM;
    }
    strcpy(s->url, req->url);
    if (body) {
        memcpy(body, req->body, (size_t)req->body_len);
    }
    s->o.method = req->method;
    if (req->method) { /* the caller's string may go */
        static char methods[PDA_NET_MAX][16];
        snprintf(methods[(s->id - 1) % PDA_NET_MAX], 16, "%s", req->method);
        s->o.method = methods[(s->id - 1) % PDA_NET_MAX];
    }
    s->o.headers = hdrs;
    s->o.body = body;
    s->o.body_len = req->body_len;
    s->o.req_cap = req_cap;
    s->o.cap = FIRST_BODY;
    s->o.limit = req->max_bytes ? req->max_bytes : PDA_HTTP_BODY_DEFAULT;
    s->o.max_redirects = (req->flags & PDA_HTTP_F_NO_REDIRECT) ? 0 : REDIRECTS_MAX;
    s->o.gzip = !(req->flags & PDA_HTTP_F_RAW);
    s->o.ctx = s;
    s->o.on_header = on_header;
    s->o.cookies = send_cookies;
    s->o.grow = grow;
    if (dl_path) {
        s->o.sink = dl_sink;
        s->o.gzip = false;
        s->o.limit = 0; /* the card's room */
        LOG_I(TAG, "downloading %s to %s from %ld", req->url, dl_path, (long)from);
    }
    LOG_I(TAG, "%s %s", req->method ? req->method : "GET", req->url);
    s_requests++;
    begin(s);
    return s->id;
}

int pda_http_answer(int id, pda_http_answer_t *out)
{
    slot_t *s = find(id, K_REQ);
    if (!s || !out) {
        return PDA_E_INVAL;
    }
    if (!s->done) {
        return PDA_E_BUSY;
    }
    memset(out, 0, sizeof(*out));
    out->status = s->status;
    out->error = s->err;
    out->length = s->len;
    snprintf(out->type, sizeof(out->type), "%s", s->err ? "" : s->http->content_type);
    return 0;
}

int pda_http_body(int id, int32_t offset, void *buf, int cap)
{
    slot_t *s = find(id, K_REQ);
    if (!s || !buf || cap < 0 || offset < 0) {
        return PDA_E_INVAL;
    }
    if (!s->done) {
        return PDA_E_BUSY;
    }
    if (offset >= s->len || !s->body) {
        return 0;
    }
    int n = s->len - offset < cap ? (int)(s->len - offset) : cap;
    memcpy(buf, s->body + offset, (size_t)n);
    return n;
}

int pda_http_header(int id, const char *name, char *out, int cap)
{
    slot_t *s = find(id, K_REQ);
    if (!s || !name || !out || cap < 1) {
        return PDA_E_INVAL;
    }
    if (!s->done) {
        return PDA_E_BUSY;
    }
    size_t nn = strlen(name);
    int o = 0;
    out[0] = '\0';
    bool any = false;
    for (const char *l = s->hdrs; l && *l;) {
        const char *end = strchr(l, '\n');
        if (!strncasecmp(l, name, nn) && l[nn] == ':') {
            const char *v = l + nn + 2;
            int vn = end ? (int)(end - v) : (int)strlen(v);
            int m = snprintf(out + o, (size_t)(cap - o), "%s%.*s", any ? ", " : "", vn, v);
            o = m < 0 || o + m >= cap ? cap - 1 : o + m;
            any = true;
        }
        l = end ? end + 1 : NULL;
    }
    return any ? o : PDA_E_NOENT;
}

const char *appnet_answer_headers(int id)
{
    slot_t *s = find(id, K_REQ);
    return s && s->done && s->hdrs ? s->hdrs : "";
}

int pda_http_url(int id, char *out, int cap)
{
    slot_t *s = find(id, K_REQ);
    if (!s || !out || cap < 1) {
        return PDA_E_INVAL;
    }
    char url[HTTP_URL_MAX];
    http_url(s->http, url, sizeof(url));
    snprintf(out, (size_t)cap, "%s", url);
    return (int)strlen(out);
}

static void free_slot(slot_t *s)
{
    if (s->kind == K_REQ && s->fd >= 0 && s->dl_path) {
        hal_fs_close(s->fd); /* stopped: the ".part" stays for PDA_DOWNLOAD_F_RESUME */
    }
    if (s->kind == K_REQ) {
        pda_free(s->dl_path);
        if (s->http) {
            http_cancel(s->http);
            if (!s->done) {
                pda_free(s->http->body);
            }
        }
        drop_request_parts(s);
        pda_free(s->body);
        pda_free(s->hdrs);
        pda_free(s->url);
        pda_free(s->http);
    } else if (s->kind == K_CONN && s->h >= 0) {
        hal_net_close(s->h);
    }
    memset(s, 0, sizeof(*s));
}

void pda_http_close(int id)
{
    slot_t *s = find(id, K_REQ);
    if (s) {
        free_slot(s);
    }
}

void pda_http_clear_cookies(void)
{
    if (jar()) {
        cookie_clear(s_jar);
        s_jar->changed = true;
    }
}

/* ---- Connections ------------------------------------------------------------------------ */

int pda_net_open(const char *host, uint16_t port, uint32_t flags)
{
    if (!host || !host[0] || strlen(host) > HAL_NET_HOST_MAX || port == 0 ||
        (flags & ~(uint32_t)(PDA_NET_F_TLS | PDA_NET_F_TOFU)) ||
        ((flags & PDA_NET_F_TOFU) && !(flags & PDA_NET_F_TLS))) {
        return PDA_E_INVAL;
    }
    for (const char *c = host; *c; c++) {
        if (!isalnum((unsigned char)*c) && *c != '.' && *c != '-' && *c != ':') {
            return PDA_E_INVAL;
        }
    }
    int ok = allowed();
    if (ok < 0) {
        return ok;
    }
    slot_t *s = take(K_CONN);
    if (!s) {
        return PDA_E_LIMIT;
    }
    snprintf(s->host, sizeof(s->host), "%s", host);
    s->port = port;
    s->tofu = (flags & PDA_NET_F_TOFU) != 0;
    unsigned hf = (flags & PDA_NET_F_TLS) ? HAL_NET_TLS : 0;
    if (s->tofu) {
        hf |= HAL_NET_TLS_ANY;
    }
    LOG_I(TAG, "connecting to %s:%u%s", host, (unsigned)port, hf ? " (TLS)" : "");
    int h = hal_net_open(host, port, hf);
    if (h < 0) {
        s->ended = true;
        post(s, PDA_NET_OPEN, map_err(h));
    }
    s->h = h;
    return s->id;
}

int pda_net_write(int id, const void *data, int len)
{
    slot_t *s = find(id, K_CONN);
    if (!s || !data || len < 0) {
        return PDA_E_INVAL;
    }
    if (s->h < 0 || s->ended) {
        return PDA_NET_E_CLOSED;
    }
    int n = hal_net_write(s->h, data, len);
    return n < 0 ? map_err(n) : n;
}

int pda_net_read(int id, void *buf, int cap)
{
    slot_t *s = find(id, K_CONN);
    if (!s || !buf || cap < 0) {
        return PDA_E_INVAL;
    }
    if (s->h < 0) {
        return PDA_NET_E_CLOSED;
    }
    int n = hal_net_read(s->h, buf, cap);
    return n < 0 ? PDA_NET_E_CLOSED : n;
}

void pda_net_close(int id)
{
    slot_t *s = find(id, K_CONN);
    if (s) {
        free_slot(s);
    }
}

int pda_net_forget_cert(const char *host, uint16_t port)
{
    if (!host || !host[0] || strlen(host) > HAL_NET_HOST_MAX) {
        return PDA_E_INVAL;
    }
    return appnet_tofu_forget(host, port);
}

/* ---- The system's side ------------------------------------------------------------------ */

bool appnet_handle(const evt_t *e)
{
    if (e->type != EVT_NET) {
        return false;
    }
    int h = HAL_NET_HANDLE(e->ctl.id);
    for (int i = 0; i < PDA_NET_MAX; i++) {
        slot_t *s = &s_slot[i];
        if (s->kind == K_REQ && !s->done && !s->waiting && s->http) {
            if (http_handle(s->http, e)) {
                if (http_done(s->http)) {
                    finished(s);
                }
                return true;
            }
        } else if (s->kind == K_CONN && s->h >= 0 && s->h == h) {
            int v = e->ctl.value;
            switch (HAL_NET_EV(e->ctl.id)) {
            case HAL_NET_EV_OPEN:
                if (v == HAL_NET_OK && s->tofu) {
                    uint8_t hash[32];
                    bool trusted = false;
                    int r = hal_net_cert(h, hash, &trusted);
                    v = r < 0 ? r : appnet_tofu_check(s->host, s->port, hash, trusted);
                    if (v < 0) {
                        hal_net_close(s->h);
                        s->h = -1;
                        s->ended = true;
                        post(s, PDA_NET_OPEN, v == PDA_NET_E_CERT_CHANGED ? v : map_err(v));
                        return true;
                    }
                }
                if (v != HAL_NET_OK) {
                    s->ended = true;
                }
                post(s, PDA_NET_OPEN, v == HAL_NET_OK ? 0 : map_err(v));
                break;
            case HAL_NET_EV_DATA:
                post(s, PDA_NET_DATA, 0);
                break;
            case HAL_NET_EV_SENT:
                post(s, PDA_NET_SENT, 0);
                break;
            case HAL_NET_EV_CLOSED:
                s->ended = true;
                post(s, PDA_NET_CLOSED, v < 0 ? map_err(v) : 0);
                break;
            default:
                break;
            }
            return true;
        }
    }
    return false;
}

void appnet_tick(void)
{
    for (int i = 0; i < PDA_NET_MAX; i++) {
        slot_t *s = &s_slot[i];
        if (s->kind != K_REQ || s->done) {
            continue;
        }
        if (s->waiting) {
            begin(s);
        } else if (s->http) {
            http_tick(s->http);
            if (http_done(s->http)) {
                finished(s);
            }
        }
    }
}

int32_t appnet_wait_ms(void)
{
    int32_t t = -1;
    for (int i = 0; i < PDA_NET_MAX; i++) {
        const slot_t *s = &s_slot[i];
        if (s->kind != K_REQ || s->done) {
            continue;
        }
        int32_t w = s->waiting ? 250 : http_wait_ms(s->http);
        if (w >= 0 && (t < 0 || w < t)) {
            t = w;
        }
    }
    return t;
}

void appnet_app_stopped(void)
{
    for (int i = 0; i < PDA_NET_MAX; i++) {
        if (s_slot[i].kind != K_FREE) {
            free_slot(&s_slot[i]);
        }
    }
    save_cookies();
    s_jar = NULL; /* the app heap goes next */
    s_net_checked = false;
}
