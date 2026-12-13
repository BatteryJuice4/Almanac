/*
 * weather.c — getting a forecast (weather.h).
 */
#include "os/weather.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/mail.h"
#include "os/wx_city.h"
#include "os/notify.h"
#include "os/sounds.h"
#include "pda.h"

enum {
    STEP_NONE,
    STEP_MET,
    STEP_NWS_POINTS,
    STEP_NWS_FORECAST,
    STEP_OWM_NOW,
    STEP_OWM_FC,
    STEP_PIRATE,
    /* extras: a failure leaves the forecast without them */
    STEP_MET_ALERTS,
    STEP_NWS_HOURLY,
    STEP_NWS_ALERTS,
};

/* ---- Settings ---- */

wx_service_t weather_service(void)
{
    int32_t s = cfg_get_int("wx.svc", WX_SVC_NONE);
    return s > WX_SVC_NONE && s < WX_SVC_COUNT ? (wx_service_t)s : WX_SVC_NONE;
}

void weather_set_service(wx_service_t s)
{
    cfg_set_int("wx.svc", s);
    cfg_save();
}

static const char *key_name(wx_service_t s)
{
    return s == WX_SVC_OWM ? "wx.key.owm" : s == WX_SVC_PIRATE ? "wx.key.pirate" : NULL;
}

void weather_key(wx_service_t s, char *out, int cap)
{
    const char *k = key_name(s);
    snprintf(out, (size_t)cap, "%s", k ? cfg_get_str(k, "") : "");
}

void weather_set_key(wx_service_t s, const char *key)
{
    const char *k = key_name(s);
    if (k) {
        /* pasted keys come with spaces around them */
        char v[WEATHER_KEY_MAX + 1];
        while (*key == ' ') {
            key++;
        }
        snprintf(v, sizeof(v), "%s", key);
        for (int n = (int)strlen(v); n > 0 && v[n - 1] == ' '; n--) {
            v[n - 1] = '\0';
        }
        cfg_set_str(k, v);
        cfg_save();
    }
}

bool weather_fahrenheit(void)
{
    int32_t f = cfg_get_int("wx.f", -1);
    return f < 0 ? weather_service() == WX_SVC_NWS : f != 0;
}

void weather_set_fahrenheit(bool f)
{
    cfg_set_int("wx.f", f ? 1 : 0);
    cfg_save();
}

const char *weather_city(void)
{
    return cfg_get_str("wx.city", "");
}

void weather_set_city(const char *tz_id)
{
    cfg_set_str("wx.city", tz_id ? tz_id : "");
    cfg_save();
}

bool weather_use_gps(void)
{
    return cfg_get_bool("wx.gps", true);
}

void weather_set_use_gps(bool on)
{
    cfg_set_bool("wx.gps", on);
    cfg_save();
}

/* ---- Places ---- */

void weather_place_city(int city, weather_place_t *p)
{
    memset(p, 0, sizeof(*p));
    const wx_city_t *c = &wx_cities[city];
    snprintf(p->name, sizeof(p->name), "%s", c->name);
    snprintf(p->tz_id, sizeof(p->tz_id), "%s", c->tz_id);
    p->lat = c->lat;
    p->lon = c->lon;
}

bool weather_place_default(weather_place_t *p)
{
    int c = wx_city_find(weather_city());
    if (c < 0) {
        int z = tz_device_index();
        c = z >= 0 ? wx_city_find(tz_zones[z].id) : -1;
    }
    if (c < 0) {
        return false;
    }
    weather_place_city(c, p);
    return true;
}

void weather_place_at(double lat, double lon, weather_place_t *p)
{
    memset(p, 0, sizeof(*p));
    p->lat = (int32_t)(lat * 10000 + (lat < 0 ? -0.5 : 0.5));
    p->lon = (int32_t)(lon * 10000 + (lon < 0 ? -0.5 : 0.5));
    p->gps = true;
    snprintf(p->name, sizeof(p->name), "Here (GPS)");
}

static bool same_place(const weather_place_t *a, const weather_place_t *b)
{
    /* GPS positions within ~1 km count as the same place */
    int32_t dl = a->lat - b->lat, dn = a->lon - b->lon;
    return a->gps == b->gps && dl > -100 && dl < 100 && dn > -100 && dn < 100;
}

void weather_place_tz(const weather_place_t *p, tz_rule_t *tz)
{
    int z = p->tz_id[0] ? tz_find(p->tz_id) : -1;
    if (z >= 0 && tz_parse_posix(tz_zones[z].posix, tz)) {
        return;
    }
    *tz = *tz_device();
}

/* ---- The card's copy ---- */

static void put_day(fs_writer_t *o, const wx_day_t *d, bool comma)
{
    fs_writer_printf(o,
                     "%s{\"day\":%ld,\"hi\":%d,\"lo\":%d,\"pop\":%d,\"precip\":%d,\"cond\":%d,"
                     "\"text\":",
                     comma ? "," : "", (long)d->day, d->hi, d->lo, d->pop, d->precip, d->cond);
    json_write_str(o, d->text);
    fs_writer_puts(o, "}");
}

int weather_cache_text(const weather_t *w, char *out, int cap)
{
    fs_writer_t o;
    fs_writer_open_mem(&o, out, cap);
    const wx_forecast_t *f = &w->f;
    fs_writer_printf(&o, "{\"v\":2,\"from\":%d,\"fetched\":%lld,\"expires\":%lld,\"lm\":", w->from,
                     (long long)w->fetched, (long long)w->expires);
    json_write_str(&o, w->last_modified);
    fs_writer_puts(&o, ",\"place\":");
    json_write_str(&o, w->place.name);
    fs_writer_printf(&o, ",\"lat\":%ld,\"lon\":%ld,\"gps\":%s,\"tz\":", (long)w->place.lat,
                     (long)w->place.lon, w->place.gps ? "true" : "false");
    json_write_str(&o, w->place.tz_id);
    fs_writer_puts(&o, ",\"note\":");
    json_write_str(&o, w->note);
    fs_writer_printf(&o,
                     ",\"time\":%lld,\"temp\":%d,\"hum\":%d,\"wind\":%d,\"dir\":%d,"
                     "\"cond\":%d,\"night\":%s,\"text\":",
                     (long long)f->time, f->temp, f->humidity, f->wind, f->wind_dir, f->cond,
                     f->night ? "true" : "false");
    json_write_str(&o, f->text);
    fs_writer_puts(&o, ",\"area\":");
    json_write_str(&o, f->place);
    fs_writer_puts(&o, ",\"days\":[");
    for (int i = 0; i < f->ndays; i++) {
        put_day(&o, &f->days[i], i > 0);
    }
    /* steps: [time, temp, pop, precip, cond, hours, night] */
    fs_writer_puts(&o, "],\"hours\":[");
    for (int i = 0; i < f->nhours; i++) {
        const wx_hour_t *h = &f->hours[i];
        fs_writer_printf(&o, "%s[%lld,%d,%d,%d,%d,%d,%d]", i ? "," : "", (long long)h->time,
                         h->temp, h->pop, h->precip, h->cond, h->hours, h->night ? 1 : 0);
    }
    fs_writer_puts(&o, "],\"alerts\":[");
    for (int i = 0; i < f->nalerts; i++) {
        const wx_alert_t *a = &f->alerts[i];
        fs_writer_puts(&o, i ? ",{\"event\":" : "{\"event\":");
        json_write_str(&o, a->event);
        fs_writer_puts(&o, ",\"area\":");
        json_write_str(&o, a->area);
        fs_writer_printf(&o, ",\"sev\":%d,\"onset\":%lld,\"ends\":%lld,\"text\":", a->severity,
                         (long long)a->onset, (long long)a->ends);
        json_write_str(&o, a->text);
        fs_writer_puts(&o, "}");
    }
    fs_writer_puts(&o, "]}\n");
    return fs_writer_mem_end(&o);
}

static void get16(json_t *j, int16_t *v)
{
    int32_t x;
    if (json_get_int(j, &x)) {
        *v = (int16_t)x;
    }
}

static void get64(json_t *j, int64_t *v)
{
    int32_t x;
    if (json_get_dec(j, 0, &x)) {
        *v = x;
    }
}

bool weather_cache_parse(weather_t *w, const char *text, int len)
{
    json_t j;
    json_init(&j, text, (size_t)len);
    char key[16];
    wx_forecast_t *f = &w->f;
    wx_clear(f);
    memset(&w->place, 0, sizeof(w->place));
    int32_t v = 0, from = 0;
    bool b;
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "v")) {
            json_get_int(&j, &v);
        } else if (!strcmp(key, "from")) {
            json_get_int(&j, &from);
        } else if (!strcmp(key, "fetched")) {
            get64(&j, &w->fetched);
        } else if (!strcmp(key, "expires")) {
            get64(&j, &w->expires);
        } else if (!strcmp(key, "lm")) {
            json_get_str(&j, w->last_modified, sizeof(w->last_modified));
        } else if (!strcmp(key, "place")) {
            json_get_str(&j, w->place.name, sizeof(w->place.name));
        } else if (!strcmp(key, "lat")) {
            json_get_int(&j, &w->place.lat);
        } else if (!strcmp(key, "lon")) {
            json_get_int(&j, &w->place.lon);
        } else if (!strcmp(key, "gps")) {
            json_get_bool(&j, &w->place.gps);
        } else if (!strcmp(key, "tz")) {
            json_get_str(&j, w->place.tz_id, sizeof(w->place.tz_id));
        } else if (!strcmp(key, "note")) {
            json_get_str(&j, w->note, sizeof(w->note));
        } else if (!strcmp(key, "time")) {
            get64(&j, &f->time);
        } else if (!strcmp(key, "temp")) {
            get16(&j, &f->temp);
        } else if (!strcmp(key, "hum")) {
            get16(&j, &f->humidity);
        } else if (!strcmp(key, "wind")) {
            get16(&j, &f->wind);
        } else if (!strcmp(key, "dir")) {
            get16(&j, &f->wind_dir);
        } else if (!strcmp(key, "cond")) {
            int32_t c = 0;
            json_get_int(&j, &c);
            f->cond = (uint8_t)(c >= 0 && c < WX_COND_COUNT ? c : 0);
        } else if (!strcmp(key, "night")) {
            if (json_get_bool(&j, &b)) {
                f->night = b;
            }
        } else if (!strcmp(key, "text")) {
            json_get_str(&j, f->text, sizeof(f->text));
        } else if (!strcmp(key, "area")) {
            json_get_str(&j, f->place, sizeof(f->place));
        } else if (!strcmp(key, "hours") && json_arr_begin(&j)) {
            while (json_arr_next(&j)) {
                int64_t x[7] = {0};
                int k = 0;
                if (!json_arr_begin(&j)) {
                    break;
                }
                while (json_arr_next(&j)) {
                    int64_t v64 = 0;
                    get64(&j, &v64);
                    if (k < 7) {
                        x[k] = v64;
                    }
                    k++;
                }
                if (k >= 7 && f->nhours < WX_HOURS && x[4] > 0 && x[4] < WX_COND_COUNT) {
                    wx_hour_t *h = &f->hours[f->nhours++];
                    h->time = x[0];
                    h->temp = (int16_t)x[1];
                    h->pop = (int16_t)x[2];
                    h->precip = (int16_t)x[3];
                    h->cond = (uint8_t)x[4];
                    h->hours = (uint8_t)x[5];
                    h->night = x[6] != 0;
                }
            }
        } else if (!strcmp(key, "alerts") && json_arr_begin(&j)) {
            while (json_arr_next(&j)) {
                if (!json_obj_begin(&j)) {
                    break;
                }
                wx_alert_t a;
                memset(&a, 0, sizeof(a));
                while (json_obj_key(&j, key, sizeof(key))) {
                    int32_t x = 0;
                    if (!strcmp(key, "event")) {
                        json_get_str(&j, a.event, sizeof(a.event));
                    } else if (!strcmp(key, "area")) {
                        json_get_str(&j, a.area, sizeof(a.area));
                    } else if (!strcmp(key, "sev")) {
                        json_get_int(&j, &x);
                        a.severity = (uint8_t)(x >= 0 && x <= WX_SEV_EXTREME ? x : 0);
                    } else if (!strcmp(key, "onset")) {
                        get64(&j, &a.onset);
                    } else if (!strcmp(key, "ends")) {
                        get64(&j, &a.ends);
                    } else if (!strcmp(key, "text")) {
                        json_get_str(&j, a.text, sizeof(a.text));
                    } else {
                        json_skip(&j);
                    }
                }
                if (a.event[0]) {
                    wx_alert_add(f, &a);
                }
            }
        } else if (!strcmp(key, "days") && json_arr_begin(&j)) {
            while (json_arr_next(&j)) {
                if (f->ndays == WX_DAYS || !json_obj_begin(&j)) {
                    json_skip(&j);
                    continue;
                }
                wx_day_t *d = &f->days[f->ndays++];
                while (json_obj_key(&j, key, sizeof(key))) {
                    int32_t x = 0;
                    if (!strcmp(key, "day")) {
                        json_get_int(&j, &d->day);
                    } else if (!strcmp(key, "hi")) {
                        get16(&j, &d->hi);
                    } else if (!strcmp(key, "lo")) {
                        get16(&j, &d->lo);
                    } else if (!strcmp(key, "pop")) {
                        get16(&j, &d->pop);
                    } else if (!strcmp(key, "precip")) {
                        get16(&j, &d->precip);
                    } else if (!strcmp(key, "cond")) {
                        json_get_int(&j, &x);
                        d->cond = (uint8_t)(x >= 0 && x < WX_COND_COUNT ? x : 0);
                    } else if (!strcmp(key, "text")) {
                        json_get_str(&j, d->text, sizeof(d->text));
                    } else {
                        json_skip(&j);
                    }
                }
            }
        } else {
            json_skip(&j);
        }
    }
    if (j.err || v < 1 || v > 2 || from <= WX_SVC_NONE || from >= WX_SVC_COUNT) {
        wx_clear(f);
        return false;
    }
    w->from = (wx_service_t)from;
    return true;
}

/* Written in the answer buffer: the answer has been read by now. */
static void cache_save(weather_t *w)
{
    int n = weather_cache_text(w, w->buf, w->cap);
    if (n > 0) {
        fs_mkdirs(FS_CARD_DIR "/.cache");
        fs_write_file(WEATHER_CACHE, w->buf, n);
    }
}

int weather_alerts_now(const weather_t *w, int64_t now, int out[WX_ALERTS])
{
    int n = 0;
    for (int i = 0; w->have && i < w->f.nalerts; i++) {
        const wx_alert_t *a = &w->f.alerts[i];
        if (!a->ends || a->ends > now) {
            out[n++] = i;
        }
    }
    return n;
}

void weather_init(weather_t *w, char *buf, int cap)
{
    memset(w, 0, sizeof(*w));
    w->buf = buf;
    w->cap = cap;
    w->http.h = -1;
    wx_clear(&w->f);
    int n = fs_read_file(WEATHER_CACHE, buf, cap);
    if (n > 0) {
        w->have = weather_cache_parse(w, buf, n);
    }
    if (!w->have) {
        w->expires = 0;
        w->last_modified[0] = w->note[0] = '\0';
    }
}

/* ---- Requests ---- */

static void fail(weather_t *w, const char *msg)
{
    snprintf(w->error, sizeof(w->error), "%s", msg);
    w->state = WEATHER_FAILED;
    w->step = STEP_NONE;
}

static bool ask(weather_t *w, int step, const char *accept, const char *if_mod)
{
    w->step = step;
    if (!http_get(&w->http, w->url, accept, if_mod, w->buf, w->cap)) {
        fail(w, w->http.err == HTTP_E_URL ? "Bad address" : mail_net_error_text(w->http.err));
        return false;
    }
    return true;
}

static bool start_service(weather_t *w, wx_service_t s)
{
    const weather_place_t *p = &w->want;
    char key[WEATHER_KEY_MAX + 1];
    w->svc = s;
    switch (s) {
    case WX_SVC_METNO: {
        wx_url_metno(p->lat, p->lon, w->url, sizeof(w->url));
        bool same = w->have && w->from == WX_SVC_METNO && same_place(&w->place, p);
        return ask(w, STEP_MET, "application/json",
                   same && w->last_modified[0] ? w->last_modified : NULL);
    }
    case WX_SVC_NWS:
        wx_url_nws_points(p->lat, p->lon, w->url, sizeof(w->url));
        return ask(w, STEP_NWS_POINTS, "application/geo+json", NULL);
    case WX_SVC_OWM:
        weather_key(s, key, sizeof(key));
        if (!wx_url_owm(false, p->lat, p->lon, key, w->url, sizeof(w->url))) {
            fail(w, key[0] ? "The OpenWeatherMap key isn't valid" : "No OpenWeatherMap key set");
            return false;
        }
        return ask(w, STEP_OWM_NOW, "application/json", NULL);
    case WX_SVC_PIRATE:
        weather_key(s, key, sizeof(key));
        if (!wx_url_pirate(p->lat, p->lon, key, w->url, sizeof(w->url))) {
            fail(w, key[0] ? "The Pirate Weather key isn't valid" : "No Pirate Weather key set");
            return false;
        }
        return ask(w, STEP_PIRATE, "application/json", NULL);
    default:
        fail(w, "No weather service chosen");
        return false;
    }
}

weather_state_t weather_refresh(weather_t *w, const weather_place_t *p, bool force)
{
    weather_cancel(w);
    w->error[0] = '\0';
    wx_service_t s = weather_service();
    if (s == WX_SVC_NONE) {
        fail(w, "No weather service chosen");
        return w->state;
    }
    /* MET Norway: a copy that has not expired is not asked for again (its terms) */
    int64_t now = hal_rtc_get();
    if (w->have && w->from == WX_SVC_METNO &&
        (s == WX_SVC_METNO || (s == WX_SVC_NWS && w->note[0])) && same_place(&w->place, p) &&
        now < w->expires && (!force || now < w->fetched + 60)) {
        w->state = WEATHER_DONE;
        return w->state;
    }
    if (hal_wifi_state() != HAL_WIFI_CONNECTED) {
        fail(w, "Wi-Fi is not connected");
        return w->state;
    }
    w->want = *p;
    weather_place_tz(p, &w->tz);
    wx_clear(&w->next);
    w->next_note[0] = w->hourly_url[0] = '\0';
    w->state = WEATHER_BUSY;
    start_service(w, s);
    return w->state;
}

/* ---- Alerts told of --------------------------------------------------------------------- */

static uint32_t s_seen[WEATHER_SEEN_MAX]; /* newest first; 0 = empty */
static bool s_seen_loaded;

static uint32_t alert_hash(const wx_alert_t *a)
{
    uint32_t h = 2166136261u; /* FNV-1a over the event, area and onset */
    const char *parts[2] = {a->event, a->area};
    for (int p = 0; p < 2; p++) {
        for (const char *c = parts[p]; *c; c++) {
            h = (h ^ (uint8_t)*c) * 16777619u;
        }
        h = (h ^ '|') * 16777619u;
    }
    for (int i = 0; i < 8; i++) {
        h = (h ^ (uint8_t)(a->onset >> (i * 8))) * 16777619u;
    }
    return h ? h : 1;
}

static void seen_load(void)
{
    char text[WEATHER_SEEN_MAX * 12 + 32];
    int len = fs_read_file(WEATHER_SEEN_FILE, text, (int)sizeof(text));
    s_seen_loaded = true;
    memset(s_seen, 0, sizeof(s_seen));
    json_t j;
    char key[8];
    int n = 0;
    if (len <= 0) {
        return;
    }
    json_init(&j, text, (size_t)len);
    if (json_obj_begin(&j)) {
        while (json_obj_key(&j, key, sizeof(key))) {
            if (strcmp(key, "seen") || !json_arr_begin(&j)) {
                json_skip(&j);
                continue;
            }
            while (json_arr_next(&j)) {
                char hex[12];
                if (json_get_str(&j, hex, sizeof(hex)) && n < WEATHER_SEEN_MAX) {
                    s_seen[n++] = (uint32_t)strtoul(hex, NULL, 16);
                }
            }
        }
    }
}

bool weather_alert_new(const wx_alert_t *a)
{
    if (!s_seen_loaded) {
        seen_load();
    }
    uint32_t h = alert_hash(a);
    for (int i = 0; i < WEATHER_SEEN_MAX; i++) {
        if (s_seen[i] == h) {
            return false;
        }
    }
    memmove(&s_seen[1], &s_seen[0], sizeof(s_seen[0]) * (WEATHER_SEEN_MAX - 1));
    s_seen[0] = h;
    fs_writer_t w;
    if (fs_writer_open(&w, WEATHER_SEEN_FILE) == 0) {
        fs_writer_puts(&w, "{\"seen\":[");
        for (int i = 0; i < WEATHER_SEEN_MAX && s_seen[i]; i++) {
            fs_writer_printf(&w, "%s\"%08lx\"", i ? "," : "", (unsigned long)s_seen[i]);
        }
        fs_writer_puts(&w, "]}\n");
        fs_writer_commit(&w);
    }
    return true;
}

/* Alerts in the new forecast not told of before go into the notification list (the
 * Weather app shows them all). */
static void notify_new_alerts(const weather_t *w)
{
    for (int i = 0; i < w->next.nalerts; i++) {
        const wx_alert_t *a = &w->next.alerts[i];
        if (weather_alert_new(a)) {
            notify_post("weather", a->event, a->area[0] ? a->area : a->text);
            snd_play(PDA_SOUND_MESSAGE);
        }
    }
}

static void done(weather_t *w, const char *note)
{
    notify_new_alerts(w);
    w->f = w->next;
    w->have = true;
    w->from = w->svc;
    w->place = w->want;
    if (w->f.place[0] && w->place.gps) {
        snprintf(w->place.name, sizeof(w->place.name), "%s", w->f.place); /* the service's name */
    }
    w->fetched = hal_rtc_get();
    snprintf(w->note, sizeof(w->note), "%s", note ? note : "");
    if (w->svc != WX_SVC_METNO) {
        w->expires = 0;
        w->last_modified[0] = '\0';
    }
    w->state = WEATHER_DONE;
    w->step = STEP_NONE;
    w->error[0] = '\0'; /* an extra that could not be asked is not an error */
    cache_save(w);
}

/* The forecast is in w->next: asks for the extras still to come, or finishes. */
static void then(weather_t *w, int after)
{
    const weather_place_t *p = &w->want;
    if (after == STEP_MET && wx_in_norway(p->lat, p->lon) &&
        wx_url_metalerts(p->lat, p->lon, w->url, sizeof(w->url)) &&
        ask(w, STEP_MET_ALERTS, "application/json", NULL)) {
        return;
    }
    if (after == STEP_NWS_FORECAST && w->hourly_url[0]) {
        snprintf(w->url, sizeof(w->url), "%s", w->hourly_url);
        if (ask(w, STEP_NWS_HOURLY, "application/geo+json", NULL)) {
            return;
        }
    }
    if ((after == STEP_NWS_FORECAST || after == STEP_NWS_HOURLY) &&
        wx_url_nws_alerts(p->lat, p->lon, w->url, sizeof(w->url)) &&
        ask(w, STEP_NWS_ALERTS, "application/geo+json", NULL)) {
        return;
    }
    done(w, w->next_note);
}

/* An extra's answer: used if it is good, then on to the next. */
static void extra_answered(weather_t *w)
{
    http_t *r = &w->http;
    int64_t now = hal_rtc_get();
    bool ok = !r->err && r->status == 200;
    int step = w->step;
    switch (step) {
    case STEP_MET_ALERTS:
        if (!ok || !wx_parse_metalerts(r->body, r->len, now, &w->next)) {
            w->next.nalerts = 0;
        }
        break;
    case STEP_NWS_HOURLY:
        if (!ok || !wx_parse_nws_hourly(r->body, r->len, &w->next)) {
            w->next.nhours = 0;
        }
        break;
    case STEP_NWS_ALERTS:
        if (!ok || !wx_parse_nws_alerts(r->body, r->len, now, &w->next)) {
            w->next.nalerts = 0;
        }
        break;
    default:
        break;
    }
    w->state = WEATHER_BUSY; /* ask() may have failed the extra: the forecast still counts */
    then(w, step);
}

static void answered(weather_t *w)
{
    http_t *r = &w->http;
    int64_t now = hal_rtc_get();
    if (w->step >= STEP_MET_ALERTS) {
        extra_answered(w);
        return;
    }
    if (r->err) {
        fail(w, r->err == HTTP_E_TIMEOUT   ? "No answer from the service"
                : r->err == HTTP_E_TOO_BIG ? "The answer was too big"
                : r->err <= HTTP_E_PROTO   ? "The service's answer wasn't understood"
                                           : mail_net_error_text(r->err));
        return;
    }
    if (r->status == 401 || r->status == 403) {
        fail(w, wx_service_needs_key(w->svc) ? "The service refused the key"
                                             : "The service refused the request");
        return;
    }
    switch (w->step) {
    case STEP_MET:
        snprintf(w->next_note, sizeof(w->next_note), "%s",
                 weather_service() == WX_SVC_NWS ? "Outside the US: forecast from MET Norway" : "");
        if (r->status == 304) { /* unchanged: the copy stays, with the new expiry */
            w->expires = r->expires ? r->expires : now + 1800;
            w->next = w->f;
            w->next.nalerts = 0; /* asked again */
            then(w, STEP_MET);
            return;
        }
        if (r->status != 200 || !wx_parse_metno(r->body, r->len, &w->tz, now, &w->next)) {
            break;
        }
        w->expires = r->expires ? r->expires : now + 1800;
        snprintf(w->last_modified, sizeof(w->last_modified), "%s", r->last_modified);
        then(w, STEP_MET);
        return;
    case STEP_NWS_POINTS: {
        char place[WX_PLACE];
        if (r->status == 404) { /* not in the US: MET Norway covers the world */
            w->svc = WX_SVC_METNO;
            start_service(w, WX_SVC_METNO);
            return;
        }
        if (r->status != 200 || !wx_parse_nws_points(r->body, r->len, w->url, w->hourly_url,
                                                     (int)sizeof(w->url), place, sizeof(place))) {
            break;
        }
        snprintf(w->next.place, sizeof(w->next.place), "%s", place);
        ask(w, STEP_NWS_FORECAST, "application/geo+json", NULL);
        return;
    }
    case STEP_NWS_FORECAST: {
        char place[WX_PLACE];
        snprintf(place, sizeof(place), "%s", w->next.place);
        if (r->status != 200 || !wx_parse_nws_forecast(r->body, r->len, &w->next)) {
            break;
        }
        snprintf(w->next.place, sizeof(w->next.place), "%s", place);
        then(w, STEP_NWS_FORECAST);
        return;
    }
    case STEP_OWM_NOW: {
        char key[WEATHER_KEY_MAX + 1];
        if (r->status != 200 || !wx_parse_owm_weather(r->body, r->len, &w->next)) {
            break;
        }
        weather_key(WX_SVC_OWM, key, sizeof(key));
        wx_url_owm(true, w->want.lat, w->want.lon, key, w->url, sizeof(w->url));
        ask(w, STEP_OWM_FC, "application/json", NULL);
        return;
    }
    case STEP_OWM_FC:
        if (r->status != 200 || !wx_parse_owm_forecast(r->body, r->len, &w->tz, &w->next)) {
            break;
        }
        done(w, NULL);
        return;
    case STEP_PIRATE:
        if (r->status != 200 || !wx_parse_pirate(r->body, r->len, &w->tz, &w->next)) {
            break;
        }
        done(w, NULL);
        return;
    default:
        return;
    }
    char msg[64];
    if (r->status == 200) {
        snprintf(msg, sizeof(msg), "The service's answer wasn't understood");
    } else {
        snprintf(msg, sizeof(msg), "The service answered %d; try again later", r->status);
    }
    fail(w, msg);
}

bool weather_handle(weather_t *w, const evt_t *e)
{
    if (w->state != WEATHER_BUSY || !http_handle(&w->http, e)) {
        return false;
    }
    if (http_done(&w->http)) {
        answered(w);
    }
    return true;
}

void weather_tick(weather_t *w)
{
    if (w->state != WEATHER_BUSY) {
        return;
    }
    http_tick(&w->http);
    if (http_done(&w->http)) {
        answered(w);
    }
}

int32_t weather_wait_ms(const weather_t *w)
{
    return w->state == WEATHER_BUSY ? http_wait_ms(&w->http) : -1;
}

void weather_cancel(weather_t *w)
{
    if (w->state == WEATHER_BUSY) {
        http_cancel(&w->http);
        w->state = WEATHER_IDLE;
        w->step = STEP_NONE;
    }
}
