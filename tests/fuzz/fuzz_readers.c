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

#include "apps/address/addr_db.h"
#include "apps/datebook/dbk_db.h"
#include "apps/datebook/dbk_rule.h"
#include "apps/expense/expense_db.h"
#include "apps/reader/reader_book.h"
#include "apps/todo/todo_db.h"
#include "fs_posix.h"
#include "hal.h"
#include "os/adpcm.h"
#include "os/aud_proto.h"
#include "os/beam.h"
#include "os/cam_proto.h"
#include "os/cookie.h"
#include "os/dbindex.h"
#include "os/fp_proto.h"
#include "os/fs.h"
#include "os/fwimg.h"
#include "os/gzip.h"
#include "os/http.h"
#include "os/image.h"
#include "os/inflate.h"
#include "os/irlink.h"
#include "os/jpeg.h"
#include "os/json.h"
#include "os/kbd_proto.h"
#include "os/link.h"
#include "os/linksec.h"
#include "os/macro_fmt.h"
#include "os/media_dec.h"
#include "os/mesh_proto.h"
#include "os/mime.h"
#include "os/native_bin.h"
#include "os/ndef.h"
#include "os/nmea.h"
#include "os/os.h"
#include "os/pkgzip.h"
#include "os/png.h"
#include "os/qr.h"
#include "os/sms_pdu.h"
#include "os/store_idx.h"
#include "os/telnet.h"
#include "os/therm_proto.h"
#include "os/tz.h"
#include "os/vt.h"
#include "os/wav.h"
#include "os/wx.h"
#include "os/zip.h"

enum {
    R_JSON, R_MIME, R_INFLATE, R_GZIP, R_NMEA, R_SMS, R_QR, R_NDEF, R_WX, R_HTTP, R_COOKIE, R_VT,
    R_TELNET, R_MESH, R_LINK, R_FWIMG, R_STORE, R_MACRO, R_TZ, R_TODO, R_PNG, R_ZIP,
    /* 2026-12-31: */
    R_JPEG, R_WAV, R_MEDIA, R_ADPCM, R_VCF, R_ICS, R_RRULE, R_EXPENSE, R_BOOK, R_BEAM, R_IRLINK,
    R_MODULE, R_PKG, R_NATIVE, R_LINKSEC, R_COUNT
};
const char *const fuzz_reader_names[R_COUNT] = {
    "json", "mime", "inflate", "gzip", "nmea", "sms", "qr", "ndef", "wx", "http", "cookie", "vt",
    "telnet", "mesh", "link", "fwimg", "store", "macro", "tz", "todo", "png", "zip",
    "jpeg", "wav", "media", "adpcm", "vcf", "ics", "rrule", "expense", "book", "beam", "irlink",
    "module", "pkg", "native", "linksec"};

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
static void quiet_tx(void *ctx, const uint8_t *wire, int n)
{
    (void)ctx, (void)wire, (void)n;
}

/* FUZZ_SHOW=1: each reader's result on stderr, to see that an input gets past the first check. */
static int show(const char *what, int rc)
{
    static int on = -1;
    if (on < 0) {
        on = getenv("FUZZ_SHOW") != NULL;
    }
    if (on) {
        fprintf(stderr, "fuzz: %s -> %d\n", what, rc);
    }
    return rc;
}

/* The work memory the readers that take one get, from the app heap as on the device (all of
 * it is given back before each input: s_heap0). */
static void *work_of(size_t n)
{
    return os_app_alloc_raw(n);
}

static bool s_ready;
static size_t s_heap0;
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
    fs_mkdirs(FS_DATA_DIR);
    s_heap0 = os_app_heap_mark();
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1 || size > (1u << 20)) {
        return 0;
    }
    setup();
    os_app_heap_release(s_heap0); /* each reader has the app's memory to itself, as an app has */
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
    case R_JPEG: {
        static uint8_t gray[64 * 64];
        int w, h;
        if (show("write", fs_write_file("/sd/f.jpg", (const char *)d, (int)n)) == 0) {
            jpeg_size("/sd/f.jpg", &w, &h);
            show("jpeg_decode_fit", jpeg_decode_fit("/sd/f.jpg", 64, 64, gray, &w, &h));
            image_kind("/sd/f.jpg");
        }
        break;
    }
    case R_WAV: {
        wav_info_t info;
        if (fs_write_file("/sd/f.wav", (const char *)d, (int)n) == 0) {
            wav_info("/sd/f.wav", &info);
            wav_info_music("/sd/f.wav", &info);
            wav_repair("/sd/f.wav");
        }
        break;
    }
    case R_MEDIA: { /* music, audiobooks and podcasts: MP3, Opus or WAV, by the name */
        static const char *const k_name[] = {"/sd/f.mp3", "/sd/f.opus", "/sd/f.ogg", "/sd/f.wav"};
        const char *name = k_name[n ? d[0] % 4 : 0]; /* the first byte picks it; the file follows */
        media_tags_t tags;
        if (n && fs_write_file(name, (const char *)d + 1, (int)n - 1) == 0) {
            show("media_tags", media_tags(name, &tags));
            void *mem = work_of(media_dec_size());
            media_dec_t *m = mem ? media_dec_open(mem, media_dec_size(), name) : NULL;
            show("media_dec_open", m != NULL);
            if (m) {
                static int16_t lr[2 * 1152];
                for (int k = 0; k < 400 && media_dec_read(m, lr, 1152) > 0; k++) {
                }
                media_dec_seek(m, 1000);
                media_dec_read(m, lr, 1152);
                media_dec_close(m);
            }
        }
        break;
    }
    case R_ADPCM: {
        static int16_t pcm[1 << 17];
        adpcm_decode_n(d, (int)n, pcm, (int)(sizeof(pcm) / sizeof(pcm[0])));
        break;
    }
    case R_VCF: { /* contacts from another program, a sync or a beam */
        if (addr_db_init() && fs_write_file(ADDR_FILE, (const char *)d, (int)n) == 0) {
            hal_fs_remove(DBX_DIR "/contacts.idx"); /* (a cache: read again) */
            int count = show("addr_db_load", addr_db_load());
            for (int r = 0; r < count && r < 64; r++) {
                for (int f = 0; f < ADDR_FIELDS; f++) {
                    (void)addr_db_field(r, f);
                }
            }
        }
        break;
    }
    case R_ICS: { /* a subscribed web calendar, or one from another program */
        if (dbk_db_init() && fs_write_file("/sd/f.ics", (const char *)d, (int)n) == 0) {
            show("dbk_db_load_file", dbk_db_load_file("/sd/f.ics"));
        }
        break;
    }
    case R_RRULE: {
        dbk_rule_t r;
        dbk_rule_parse(t, &r, out, 64);
        break;
    }
    case R_EXPENSE: {
        static exp_rec_t e;
        int32_t cents;
        exp_db_parse_row(t, (int)n, &e);
        exp_parse_amount(t, &cents);
        break;
    }
    case R_BOOK: { /* EPUB and HTML books */
        static rb_toc_t toc;
        const char *name = n && d[0] & 1 ? "/sd/f.epub" : "/sd/f.html"; /* (then the file) */
        void *work = work_of(RB_WORK_SIZE);
        if (n && work && fs_write_file(name, (const char *)d + 1, (int)n - 1) == 0) {
            show("rb_convert", rb_convert(name, "/sd/f.txt", &toc, work, RB_WORK_SIZE));
        }
        break;
    }
    case R_BEAM: { /* from another Almanac, over IrDA, NFC or Bluetooth */
        static beam_info_t b;
        beam_parse(d, (int)n, &b);
        break;
    }
    case R_IRLINK: {
        static irlink_t l;
        static uint8_t buf[4096];
        irlink_init(&l, quiet_tx, NULL, buf, sizeof(buf), "fuzz");
        irlink_listen(&l, true);
        size_t step = n ? 1 + d[0] % 48 : 1;
        uint32_t now = 0;
        for (size_t i = 0; i < n; i += step, now += 5) {
            irlink_feed(&l, d + i, (int)(i + step <= n ? step : n - i), now);
            irlink_tick(&l, now);
        }
        irlink_stop(&l);
        break;
    }
    case R_MODULE: { /* the camera, keyboard, fingerprint, audio and thermal modules' links */
        static cam_rx_t cr;
        static kbd_rx_t kr;
        static fp_rx_t fr;
        cam_rx_init(&cr);
        kbd_rx_init(&kr);
        fp_rx_init(&fr, 0xFFFFFFFFu);
        for (size_t i = 0; i < n; i++) {
            if (cam_rx_byte(&cr, d[i])) {
                cam_info_t ci;
                cam_strip_t cs;
                cam_unpack_info(cr.payload, cr.len, &ci);
                cam_unpack_strip(cr.payload, cr.len, &cs);
            }
            if (kbd_rx_byte(&kr, d[i])) {
                kbd_info_t ki;
                kbd_unpack_info(kr.payload, kr.len, &ki);
            }
            fp_rx_byte(&fr, d[i]);
        }
        cam_info_t ci; /* the payloads also straight, as a CRC is seldom guessed */
        static cam_strip_t cs;
        kbd_info_t ki;
        cam_unpack_info(d, (int)n, &ci);
        cam_unpack_strip(d, (int)n, &cs);
        kbd_unpack_info(d, (int)n, &ki);
        aud_info_t ai;
        aud_credit_t ac;
        uint16_t num;
        uint8_t peak;
        const uint8_t *blk;
        int blen;
        aud_unpack_info(d, (int)n, &ai);
        aud_unpack_credit(d, (int)n, &ac);
        aud_unpack_block(d, (int)n, &num, &peak, &blk);
        aud_unpack_data(d, (int)n, &num, &blk, &blen);
        therm_info_t ti;
        static therm_part_t tp;
        therm_unpack_info(d, (int)n, &ti);
        therm_unpack_part(d, (int)n, &tp);
        break;
    }
    case R_PKG: { /* an app package (.pda) from the store, a web page or the card */
        unsigned bytes, files;
        void *work = work_of(256 * 1024);
        if (work && fs_write_file("/sd/f.pda", (const char *)d, (int)n) == 0) {
            show("pkgzip_check", pkgzip_check("/sd/f.pda", work, 256 * 1024, &bytes, &files));
        }
        break;
    }
    case R_NATIVE: { /* a native app's code */
        pda_bin_header_t h;
        char err[128];
        if (n < sizeof(h)) {
            break;
        }
        memcpy(&h, d, sizeof(h));
        if (native_bin_check(&h, (uint32_t)n, err, sizeof(err)) && h.header_size <= n) {
            uint32_t want = native_bin_mem_size(&h);
            uint32_t body = h.image_size + 4u * h.reloc_count;
            if (want <= (1u << 20) && body <= want && body <= n - h.header_size) {
                uint8_t *mem = work_of(want);
                if (mem) {
                    memcpy(mem, d + h.header_size, body);
                    native_bin_place(&h, mem, 0x20040000u, err, sizeof(err));
                }
            }
        }
        break;
    }
    case R_LINKSEC: { /* sealed sync messages from a computer that isn't the paired one */
        static const uint8_t key[LINKSEC_KEY] = {7}, npc[LINKSEC_NONCE] = {1}, ndev[LINKSEC_NONCE] = {2};
        static uint8_t o[1 << 17];
        linksec_session_t ss;
        linksec_session(&ss, key, npc, ndev, true);
        size_t at = 0;
        while (at + 2 <= n) { /* each message: a 2-byte length, then the bytes */
            size_t len = (size_t)d[at] | (size_t)d[at + 1] << 8;
            at += 2;
            if (len > n - at || len > sizeof(o)) {
                break;
            }
            if (linksec_open(&ss, d + at, (int)len, o) < 0) {
                break;
            }
            at += len;
        }
        linksec_session_end(&ss);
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
