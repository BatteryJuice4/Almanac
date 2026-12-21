/* fuzz_readers.c — libFuzzer harness for the readers of what comes from outside: files on
 * the card, the network, radios and modules. The first byte picks the reader; the rest is its
 * input. Built only with -DPDA_FUZZ=ON and clang (tools/fuzz.sh); every reader must survive
 * any bytes without a crash, a read or write outside its buffers, or undefined behaviour. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "apps/todo/todo_db.h"
#include "fs_posix.h"
#include "hal.h"
#include "os/cookie.h"
#include "os/fs.h"
#include "os/fwimg.h"
#include "os/gzip.h"
#include "os/http.h"
#include "os/inflate.h"
#include "os/json.h"
#include "os/link.h"
#include "os/macro_fmt.h"
#include "os/mesh_proto.h"
#include "os/mime.h"
#include "os/ndef.h"
#include "os/nmea.h"
#include "os/png.h"
#include "os/qr.h"
#include "os/sms_pdu.h"
#include "os/store_idx.h"
#include "os/telnet.h"
#include "os/tz.h"
#include "os/vt.h"
#include "os/wx.h"
#include "os/zip.h"

enum {
    R_JSON, R_MIME, R_INFLATE, R_GZIP, R_NMEA, R_SMS, R_QR, R_NDEF, R_WX, R_HTTP, R_COOKIE, R_VT,
    R_TELNET, R_MESH, R_LINK, R_FWIMG, R_STORE, R_MACRO, R_TZ, R_TODO, R_PNG, R_ZIP, R_COUNT
};
const char *const fuzz_reader_names[R_COUNT] = {
    "json", "mime", "inflate", "gzip", "nmea", "sms", "qr", "ndef", "wx", "http", "cookie", "vt",
    "telnet", "mesh", "link", "fwimg", "store", "macro", "tz", "todo", "png", "zip"};

/* A copy ending in NUL, for the readers that take text. */
static char *text_of(const uint8_t *d, size_t n)
{
    char *t = malloc(n + 1);
    memcpy(t, d, n);
    t[n] = 0;
    return t;
}

/* Walks any JSON value, as the readers do. */
static void json_walk(json_t *j, int depth)
{
    char s[64];
    int32_t v;
    switch (json_peek(j)) {
    case JSON_OBJ:
        if (depth > 40 || !json_obj_begin(j)) {
            json_skip(j);
            return;
        }
        while (json_obj_key(j, s, sizeof(s))) {
            json_walk(j, depth + 1);
        }
        return;
    case JSON_ARR:
        if (depth > 40 || !json_arr_begin(j)) {
            json_skip(j);
            return;
        }
        while (json_arr_next(j)) {
            json_walk(j, depth + 1);
        }
        return;
    case JSON_STR:
        json_get_str(j, s, sizeof(s));
        return;
    case JSON_NUM:
        if (!json_get_int(j, &v)) {
            json_skip(j);
        }
        return;
    default:
        json_skip(j);
    }
}

typedef struct {
    const uint8_t *d;
    size_t n, pos;
} reader_t;
static int rd(void *ctx, uint8_t *buf, int cap)
{
    reader_t *r = ctx;
    size_t k = r->n - r->pos < (size_t)cap ? r->n - r->pos : (size_t)cap;
    memcpy(buf, r->d + r->pos, k);
    r->pos += k;
    return (int)k;
}
static int sink(void *ctx, const uint8_t *data, int n)
{
    size_t *total = ctx;
    *total += (size_t)n;
    return *total > (1u << 22) ? -1 : 0; /* a bomb: stop at 4 MB */
}
static void quiet_send(void *ctx, const void *data, int n)
{
    (void)ctx, (void)data, (void)n;
}

static bool s_ready;
static void setup(void)
{
    if (s_ready) {
        return;
    }
    s_ready = true;
    char root[64];
    snprintf(root, sizeof(root), "/tmp/pda-fuzz-%d", (int)getpid());
    char cmd[160];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s' && mkdir -p '%s/sd'", root, root);
    if (system(cmd) != 0) {
        abort();
    }
    fs_posix_set_root(root);
    hal_fs_init();
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1 || size > (1u << 20)) {
        return 0;
    }
    setup();
    const int which = data[0] % R_COUNT;
    const uint8_t *d = data + 1;
    const size_t n = size - 1;
    char *t = text_of(d, n);
    static char out[8192];
    switch (which) {
    case R_JSON: {
        json_t j;
        json_init(&j, t, n);
        json_walk(&j, 0);
        break;
    }
    case R_MIME: {
        static mime_summary_t s;
        static mime_body_t b;
        mime_summary(t, (int)n, &s);
        mime_body(t, (int)n, out, sizeof(out), &b);
        mime_body_marks(t, (int)n, out, sizeof(out), &b);
        mime_header(t, (int)n, "Subject", out, 256);
        mime_decode_words(t, out, sizeof(out));
        mime_addr_display(t, out, 256);
        int64_t utc;
        mime_parse_date(t, &utc);
        break;
    }
    case R_INFLATE: {
        static inflate_t z;
        reader_t r = {d, n, 0};
        size_t total = 0;
        memset(&z, 0, sizeof(z));
        z.read = rd, z.read_ctx = &r, z.write = sink, z.write_ctx = &total;
        inflate_run(&z);
        break;
    }
    case R_GZIP: {
        static inflate_t z;
        size_t total = 0;
        memset(&z, 0, sizeof(z));
        gzip_unpack(d, (int)n, &z, sink, &total);
        break;
    }
    case R_NMEA: {
        nmea_t m;
        nmea_init(&m);
        nmea_feed(&m, d, (int)n);
        break;
    }
    case R_SMS: {
        sms_deliver_t s;
        sms_decode_deliver(t, &s);
        sms_decode_submit(t, &s);
        sms_number_clean(t, out, 64);
        break;
    }
    case R_QR: {
        qr_wifi_t w;
        static qr_alm_t a;
        qr_classify(t, (int)n);
        qr_parse_wifi(t, (int)n, &w);
        qr_mecard_to_vcard(t, (int)n, out, sizeof(out));
        qr_parse_almanac(t, (int)n, &a);
        break;
    }
    case R_NDEF: {
        int count;
        uint32_t off, len;
        ndef_valid(d, (uint32_t)n, &count);
        ndef_t2_find(d, (uint32_t)n, &off, &len);
        break;
    }
    case R_WX: {
        static wx_forecast_t f;
        static const tz_rule_t tz;
        char a[256], b[256];
        const int64_t now = 1798761600; /* 2027-01-01 */
        memset(&f, 0, sizeof(f));
        switch (n ? d[0] % 9 : 0) {
        case 0: wx_parse_metno(t, (int)n, &tz, now, &f); break;
        case 1: wx_parse_nws_points(t, (int)n, a, b, 256, out, 256); break;
        case 2: wx_parse_nws_forecast(t, (int)n, &f); break;
        case 3: wx_parse_nws_hourly(t, (int)n, &f); break;
        case 4: wx_parse_nws_alerts(t, (int)n, now, &f); break;
        case 5: wx_parse_metalerts(t, (int)n, now, &f); break;
        case 6: wx_parse_owm_weather(t, (int)n, &f); break;
        case 7: wx_parse_owm_forecast(t, (int)n, &tz, &f); break;
        default: wx_parse_pirate(t, (int)n, &tz, &f); break;
        }
        break;
    }
    case R_HTTP: {
        http_t r;
        memset(&r, 0, sizeof(r));
        http_reset_answer(&r, out, sizeof(out));
        size_t step = n ? 1 + d[0] % 64 : 1;
        for (size_t i = 0; i < n; i += step) {
            if (!http_feed(&r, t + i, (int)(i + step <= n ? step : n - i))) {
                break;
            }
        }
        http_feed_end(&r);
        bool tls;
        char host[64], path[256];
        uint16_t port;
        http_parse_url(t, &tls, host, sizeof(host), &port, path, sizeof(path));
        http_parse_date(t);
        break;
    }
    case R_COOKIE: {
        static cookie_jar_t j;
        memset(&j, 0, sizeof(j));
        cookie_load(&j, t, 1798761600);
        cookie_set(&j, true, "example.org", "/", t, 1798761600);
        cookie_header(&j, true, "example.org", "/a", 1798761600, out, sizeof(out));
        cookie_save(&j, 1798761600, out, sizeof(out));
        break;
    }
    case R_VT: {
        static void *mem;
        static vt_t vt;
        if (!mem) {
            mem = malloc(vt_mem_size(80, 30, 50));
        }
        vt_init(&vt, mem, 80, 30, 50, n ? 1 + d[0] % 80 : 40, n > 1 ? 1 + d[1] % 30 : 20);
        vt_write(&vt, d, (int)n);
        break;
    }
    case R_TELNET: {
        telnet_t tn;
        static uint8_t o[1 << 20];
        telnet_init(&tn, "xterm", 40, 20, quiet_send, NULL);
        telnet_rx(&tn, d, (int)n, o);
        telnet_tx(d, (int)n > (1 << 19) ? 1 << 19 : (int)n, o);
        break;
    }
    case R_MESH: {
        mesh_info_t i;
        mesh_node_t nd;
        mesh_text_t tx;
        uint32_t to;
        uint8_t ch;
        bool ack;
        mesh_unpack_info(d, (int)n, &i);
        mesh_unpack_node(d, (int)n, &nd);
        mesh_unpack_text(d, (int)n, &tx);
        mesh_unpack_send(d, (int)n, &to, &ch, &ack, out, 256);
        break;
    }
    case R_LINK: {
        static link_req_t q;
        link_parse(d, (int)n, &q);
        link_header(d, (int)n, "uid", out, 256);
        break;
    }
    case R_FWIMG: {
        static fwimg_manifest_t m;
        static const uint8_t key[32] = {1, 2, 3};
        fwimg_check(d, (int)n, key, &m);
        fwimg_check(d, (int)n, NULL, &m);
        break;
    }
    case R_STORE: {
        static store_idx_t idx;
        static store_app_t apps[16];
        static store_page_t p;
        store_idx_parse(t, n, &idx, apps, 16);
        store_page_parse(t, n, &p, out, sizeof(out));
        store_version_cmp(t, "1.2.3");
        break;
    }
    case R_MACRO: {
        static macro_step_t s;
        if (macro_parse(t, &s)) {
            macro_format(&s, out, sizeof(out));
            macro_describe(&s, out, sizeof(out));
        }
        break;
    }
    case R_TZ: {
        tz_rule_t r;
        tz_parse_posix(t, &r);
        break;
    }
    case R_TODO: {
        static todo_t item;
        todo_db_parse(t, (int)n, &item);
        break;
    }
    case R_PNG: {
        static uint8_t gray[64 * 64];
        int w, h;
        if (fs_write_file("/sd/f.png", (const char *)d, (int)n) == 0) {
            png_size("/sd/f.png", &w, &h);
            png_decode_fit("/sd/f.png", 64, 64, gray, &w, &h);
        }
        break;
    }
    case R_ZIP: {
        static uint8_t buf[1 << 17];
        static inflate_t work;
        zip_t z;
        if (fs_write_file("/sd/f.zip", (const char *)d, (int)n) == 0 && zip_open(&z, "/sd/f.zip", buf, sizeof(buf)) == 0) {
            uint32_t pos = 0;
            zip_entry_t e;
            for (int k = 0; k < 64 && zip_next(&z, &pos, &e); k++) {
                size_t total = 0;
                zip_extract(&z, &e, &work, sink, &total);
            }
            zip_close(&z);
        }
        break;
    }
    }
    free(t);
    return 0;
}
