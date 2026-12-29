/* store.c — the app store's service (see store.h, docs/store.md). */
#include "os/store.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/pkg.h"

#define TAG       "store"
#define FILE_PATH "/flash/store.json"
/* Where each installed app came from, on the card beside the apps: the device's Store and
 * Almanac Desktop both write it, so either knows an update from an app's own source. */
#define ORIGINS_PATH "/sd/PDA/apps/.origins.json"

typedef struct {
    store_source_t sources[STORE_SOURCES_MAX];
    int nsources;
    char ids[STORE_ORIGINS_MAX][PKG_ID_MAX + 1];
    uint8_t from[STORE_ORIGINS_MAX]; /* index into urls */
    char urls[STORE_SOURCES_MAX * 2][STORE_URL_MAX];
    int nurls, norigins;
} saved_t;

#define TEXT_CAP 32768 /* STORE_ORIGINS_MAX origins with long addresses */

/* Lent by the Store app (store_begin): no static SRAM while it isn't running. */
static saved_t *s_work;
static char *s_text;
#define s_saved (*s_work)

size_t store_work_size(void)
{
    return sizeof(saved_t) + TEXT_CAP;
}

void store_begin(void *work)
{
    s_work = work;
    s_text = (char *)work + sizeof(saved_t);
}

void store_end(void)
{
    s_work = NULL;
    s_text = NULL;
}

static int url_slot(saved_t *s, const char *url)
{
    for (int i = 0; i < s->nurls; i++) {
        if (!strcmp(s->urls[i], url)) {
            return i;
        }
    }
    if (s->nurls >= (int)(sizeof(s->urls) / sizeof(s->urls[0]))) {
        return -1;
    }
    snprintf(s->urls[s->nurls], STORE_URL_MAX, "%s", url);
    return s->nurls++;
}

static void read_origins(saved_t *s, json_t *j)
{
    char id[PKG_ID_MAX + 1];
    s->norigins = 0;
    while (json_obj_key(j, id, sizeof(id))) {
        char url[STORE_URL_MAX];
        if (json_get_str(j, url, sizeof(url)) && pkg_valid_id(id) &&
            s->norigins < STORE_ORIGINS_MAX) {
            int slot = url_slot(s, url);
            if (slot >= 0) {
                snprintf(s->ids[s->norigins], sizeof(s->ids[0]), "%s", id);
                s->from[s->norigins++] = (uint8_t)slot;
            }
        }
    }
}

/* The card's origins file; false if there is none (or it isn't one). */
static bool load_card_origins(saved_t *s)
{
    int n = fs_read_file(ORIGINS_PATH, s_text, TEXT_CAP);
    if (n <= 0) {
        return false;
    }
    json_t j;
    json_init(&j, s_text, (size_t)n);
    char key[16];
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "origins") && json_obj_begin(&j)) {
            read_origins(s, &j);
        } else {
            json_skip(&j);
        }
    }
    return true;
}

/* The sources from flash; the origins from the card, or (a card without the file yet, as
 * before 2026-12-10) from flash. */
static void load(saved_t *s)
{
    memset(s, 0, sizeof(*s));
    char *text = s_text;
    int n = fs_read_file(FILE_PATH, text, TEXT_CAP);
    if (n > 0) {
        json_t j;
        json_init(&j, text, (size_t)n);
        char key[16];
        if (json_obj_begin(&j)) {
            while (json_obj_key(&j, key, sizeof(key))) {
                if (!strcmp(key, "sources") && json_arr_begin(&j)) {
                    while (json_arr_next(&j)) {
                        store_source_t src = {0};
                        char hex[72] = "", k[8];
                        bool key_ok = false;
                        if (!json_obj_begin(&j)) {
                            break;
                        }
                        while (json_obj_key(&j, k, sizeof(k))) {
                            if (!strcmp(k, "name")) {
                                json_get_str(&j, src.name, sizeof(src.name));
                            } else if (!strcmp(k, "url")) {
                                json_get_str(&j, src.url, sizeof(src.url));
                            } else if (!strcmp(k, "key")) {
                                key_ok =
                                    json_get_str(&j, hex, sizeof(hex)) && store_hex32(hex, src.key);
                            } else {
                                json_skip(&j);
                            }
                        }
                        if (key_ok && src.url[0] && s->nsources < STORE_SOURCES_MAX) {
                            s->sources[s->nsources++] = src;
                        }
                    }
                } else if (!strcmp(key, "origins") && json_obj_begin(&j)) {
                    read_origins(s, &j);
                } else {
                    json_skip(&j);
                }
            }
        }
    }
    int flash_origins = s->norigins;
    if (!load_card_origins(s)) {
        s->norigins = flash_origins;
    }
}

static void write_origins(fs_writer_t *w, const saved_t *s)
{
    fs_writer_puts(w, "\"origins\": {");
    for (int i = 0; i < s->norigins; i++) {
        fs_writer_puts(w, i ? ",\n  " : "\n  ");
        json_write_str(w, s->ids[i]);
        fs_writer_puts(w, ": ");
        json_write_str(w, s->urls[s->from[i]]);
    }
    fs_writer_puts(w, "}");
}

/* The sources, on flash (the origins are on the card now: an empty object is kept for
 * the format's sake). */
static bool save_origins(const saved_t *s);

static bool save(const saved_t *s)
{
    if (s->norigins > 0) {
        save_origins(s); /* moved to the card, if they were still on flash */
    }
    fs_writer_t w;
    if (fs_writer_open(&w, FILE_PATH) < 0) {
        return false;
    }
    fs_writer_puts(&w, "{\"sources\": [");
    for (int i = 0; i < s->nsources; i++) {
        const store_source_t *src = &s->sources[i];
        fs_writer_puts(&w, i ? ",\n  {\"name\": " : "\n  {\"name\": ");
        json_write_str(&w, src->name);
        fs_writer_puts(&w, ", \"url\": ");
        json_write_str(&w, src->url);
        fs_writer_puts(&w, ", \"key\": \"");
        for (int b = 0; b < STORE_KEY_BYTES; b++) {
            fs_writer_printf(&w, "%02x", src->key[b]);
        }
        fs_writer_puts(&w, "\"}");
    }
    fs_writer_puts(&w, "],\n \"origins\": {}}\n");
    return fs_writer_commit(&w) >= 0;
}

static bool save_origins(const saved_t *s)
{
    fs_writer_t w;
    fs_mkdirs("/sd/PDA/apps");
    if (fs_writer_open(&w, ORIGINS_PATH) < 0) {
        return false;
    }
    fs_writer_puts(&w, "{");
    write_origins(&w, s);
    fs_writer_puts(&w, "}\n");
    return fs_writer_commit(&w) >= 0;
}

int store_sources(store_source_t *out, int cap)
{
    if (!s_work) {
        return 0;
    }
    load(&s_saved);
    int n = s_saved.nsources < cap ? s_saved.nsources : cap;
    memcpy(out, s_saved.sources, sizeof(store_source_t) * (size_t)n);
    return n;
}

bool store_source_add(const store_source_t *src)
{
    if (!s_work) {
        return false;
    }
    load(&s_saved);
    int i = 0;
    while (i < s_saved.nsources && strcmp(s_saved.sources[i].url, src->url) != 0) {
        i++;
    }
    if (i == STORE_SOURCES_MAX) {
        return false;
    }
    s_saved.sources[i] = *src;
    if (i == s_saved.nsources) {
        s_saved.nsources++;
    }
    return save(&s_saved);
}

bool store_source_remove(const char *url)
{
    if (!s_work) {
        return false;
    }
    load(&s_saved);
    for (int i = 0; i < s_saved.nsources; i++) {
        if (!strcmp(s_saved.sources[i].url, url)) {
            memmove(&s_saved.sources[i], &s_saved.sources[i + 1],
                    sizeof(store_source_t) * (size_t)(s_saved.nsources - i - 1));
            s_saved.nsources--;
            return save(&s_saved);
        }
    }
    return false;
}

bool store_source_url(const char *typed, char *out, int cap)
{
    while (*typed == ' ') {
        typed++;
    }
    char t[STORE_URL_MAX];
    snprintf(t, sizeof(t), "%s", typed);
    int n = (int)strlen(t);
    while (n && (t[n - 1] == ' ' || t[n - 1] == '/')) {
        t[--n] = '\0';
    }
    if (!n || strchr(t, ' ')) {
        return false;
    }
    const char *gh = NULL;
    if (!strncmp(t, "github.com/", 11)) {
        gh = t + 11;
    } else if (!strncmp(t, "https://github.com/", 19)) {
        gh = t + 19;
    }
    int w;
    if (gh) {
        const char *slash = strchr(gh, '/');
        if (!slash || slash == gh || !slash[1] || strchr(slash + 1, '/')) {
            return false; /* OWNER/REPO */
        }
        w = snprintf(out, (size_t)cap, "https://raw.githubusercontent.com/%s/HEAD/almanac/", gh);
    } else if (strstr(t, "://")) {
        if (strncmp(t, "https://", 8) && strncmp(t, "http://", 7)) {
            return false;
        }
        w = snprintf(out, (size_t)cap, "%s/", t);
    } else {
        w = snprintf(out, (size_t)cap, "https://%s/", t);
    }
    bool tls;
    char host[HTTP_HOST_MAX + 1], path[HTTP_PATH_MAX + 1];
    uint16_t port;
    return w > 0 && w < cap &&
           http_parse_url(out, &tls, host, sizeof(host), &port, path, sizeof(path));
}

void store_fingerprint(const uint8_t key[STORE_KEY_BYTES], char out[40])
{
    static const char L[] = "bcdfghjklmnpqrstvwxz";
    uint8_t h[32];
    sha256_t s;
    sha256_init(&s);
    sha256_update(&s, key, STORE_KEY_BYTES);
    sha256_final(&s, h);
    int o = 0;
    for (int g = 0; g < 8; g++) {
        if (g) {
            out[o++] = ' ';
        }
        unsigned v = (unsigned)h[g * 2] << 8 | h[g * 2 + 1];
        for (int i = 0; i < 4; i++) {
            out[o++] = L[v % 20];
            v /= 20;
        }
    }
    out[o] = '\0';
}

bool store_origin(const char *id, char *url, int cap)
{
    if (!s_work) {
        return false;
    }
    load(&s_saved);
    for (int i = 0; i < s_saved.norigins; i++) {
        if (!strcmp(s_saved.ids[i], id)) {
            snprintf(url, (size_t)cap, "%s", s_saved.urls[s_saved.from[i]]);
            return true;
        }
    }
    return false;
}

void store_set_origin(const char *id, const char *url)
{
    if (!s_work) {
        return;
    }
    load(&s_saved);
    int i = 0;
    while (i < s_saved.norigins && strcmp(s_saved.ids[i], id) != 0) {
        i++;
    }
    if (!url) {
        if (i < s_saved.norigins) {
            memmove(&s_saved.ids[i], &s_saved.ids[i + 1],
                    sizeof(s_saved.ids[0]) * (size_t)(s_saved.norigins - i - 1));
            memmove(&s_saved.from[i], &s_saved.from[i + 1], (size_t)(s_saved.norigins - i - 1));
            s_saved.norigins--;
            save_origins(&s_saved);
        }
        return;
    }
    int slot = url_slot(&s_saved, url);
    if (slot < 0 || (i == s_saved.norigins && i == STORE_ORIGINS_MAX)) {
        LOG_W(TAG, "no room to remember where %s came from", id);
        return;
    }
    snprintf(s_saved.ids[i], sizeof(s_saved.ids[0]), "%s", id);
    s_saved.from[i] = (uint8_t)slot;
    if (i == s_saved.norigins) {
        s_saved.norigins++;
    }
    save_origins(&s_saved);
}

/* ---- Downloads ---- */

static int to_file(void *ctx, const char *data, int n)
{
    store_get_t *g = ctx;
    sha256_update(&g->sum, data, (size_t)n);
    return hal_fs_write(g->fd, data, n) == n ? 0 : -1;
}

static void finish(store_get_t *g)
{
    http_t *r = &g->http;
    if (g->fd >= 0) {
        if (hal_fs_close(g->fd) < 0 && !r->err) {
            r->err = HTTP_E_MEM;
        }
        g->fd = -1;
        sha256_final(&g->sum, g->digest);
    }
    if (r->err) {
        snprintf(g->error, sizeof(g->error),
                 r->err == HTTP_E_TOO_BIG   ? "The file is too large."
                 : r->err == HTTP_E_TIMEOUT ? "The source didn't respond."
                 : r->err == HTTP_E_MEM     ? "The SD card is full or read-only."
                                            : "Couldn't reach the source.");
        g->state = STORE_GET_FAILED;
    } else if (r->status != 200) {
        snprintf(g->error, sizeof(g->error), "The source answered %d.", r->status);
        g->state = STORE_GET_FAILED;
    } else {
        g->state = STORE_GET_DONE;
    }
}

bool store_get(store_get_t *g, const char *url, char *buf, int cap, const char *path, int32_t limit)
{
    memset(g, 0, sizeof(*g));
    g->fd = -1;
    g->state = STORE_GET_FAILED;
    if (hal_wifi_state() != HAL_WIFI_CONNECTED) {
        snprintf(g->error, sizeof(g->error), "Not connected to Wi-Fi.");
        return false;
    }
    http_opts_t o = {.req_buf = g->req,
                     .req_cap = sizeof(g->req),
                     .buf = buf,
                     .cap = cap,
                     .limit = limit,
                     .max_redirects = 3,
                     .ctx = g};
    if (path) {
        g->fd = hal_fs_open(path, HAL_FS_WRITE);
        if (g->fd < 0) {
            snprintf(g->error, sizeof(g->error), "Can't write to the SD card.");
            return false;
        }
        sha256_init(&g->sum);
        o.sink = to_file;
    }
    if (!http_request(&g->http, url, &o)) {
        finish(g);
        if (g->state != STORE_GET_FAILED) {
            g->state = STORE_GET_FAILED;
        }
        snprintf(g->error, sizeof(g->error), "Not an address the store can use.");
        return false;
    }
    g->state = STORE_GET_BUSY;
    return true;
}

bool store_get_handle(store_get_t *g, const evt_t *e)
{
    if (g->state != STORE_GET_BUSY || !http_handle(&g->http, e)) {
        return false;
    }
    if (http_done(&g->http)) {
        finish(g);
    }
    return true;
}

void store_get_tick(store_get_t *g)
{
    if (g->state != STORE_GET_BUSY) {
        return;
    }
    http_tick(&g->http);
    if (http_done(&g->http)) {
        finish(g);
    }
}

void store_get_cancel(store_get_t *g)
{
    if (g->state == STORE_GET_BUSY) {
        http_cancel(&g->http);
        if (g->fd >= 0) {
            hal_fs_close(g->fd);
            g->fd = -1;
        }
        g->state = STORE_GET_IDLE;
    }
}

int store_get_bytes(const store_get_t *g)
{
    return g->http.len;
}
