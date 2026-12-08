/*
 * wx.c — the forecast model and the services' parsers (wx.h).
 *
 * The answers are read with the OS's streaming JSON reader (os/json.c): no tree is
 * built, so a 40 KB MET Norway forecast needs only its text in memory. Values a service
 * leaves out (or sends as null) stay WX_NONE.
 */
#include "os/wx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os/dt.h"
#include "os/json.h"

#define DAYS_MAX 12 /* days a service may cover before the first WX_DAYS are kept */

void wx_clear(wx_forecast_t *f)
{
    memset(f, 0, sizeof(*f));
    f->temp = f->humidity = f->wind = f->wind_dir = WX_NONE;
    for (int i = 0; i < WX_DAYS; i++) {
        wx_day_t *d = &f->days[i];
        d->hi = d->lo = d->pop = d->precip = WX_NONE;
    }
}

/* ---- Services ---- */

const char *wx_service_name(wx_service_t s)
{
    switch (s) {
    case WX_SVC_METNO:
        return "MET Norway";
    case WX_SVC_NWS:
        return "National Weather Service";
    case WX_SVC_OWM:
        return "OpenWeatherMap";
    case WX_SVC_PIRATE:
        return "Pirate Weather";
    default:
        return "None";
    }
}

const char *wx_service_credit(wx_service_t s)
{
    switch (s) {
    case WX_SVC_METNO:
        return "Data from MET Norway";
    case WX_SVC_NWS:
        return "Data: US National Weather Service";
    case WX_SVC_OWM:
        return "Weather data provided by OpenWeather";
    case WX_SVC_PIRATE:
        return "Data: Pirate Weather";
    default:
        return "";
    }
}

bool wx_service_needs_key(wx_service_t s)
{
    return s == WX_SVC_OWM || s == WX_SVC_PIRATE;
}

const char *wx_cond_name(wx_cond_t c)
{
    static const char *const names[WX_COND_COUNT] = {
        "",           "Clear",   "Partly cloudy", "Cloudy", "Fog",           "Drizzle", "Rain",
        "Heavy rain", "Showers", "Sleet",         "Snow",   "Thunderstorms", "Windy",
    };
    return c < WX_COND_COUNT ? names[c] : "";
}

void wx_coord_text(int32_t v, char *out, int cap)
{
    int32_t a = v < 0 ? -v : v;
    snprintf(out, (size_t)cap, "%s%ld.%04ld", v < 0 ? "-" : "", (long)(a / 10000),
             (long)(a % 10000));
}

bool wx_url_metno(int32_t lat, int32_t lon, char *out, int cap)
{
    char la[16], lo[16];
    wx_coord_text(lat, la, sizeof(la));
    wx_coord_text(lon, lo, sizeof(lo));
    int n = snprintf(out, (size_t)cap,
                     "https://api.met.no/weatherapi/locationforecast/2.0/compact?lat=%s&lon=%s", la,
                     lo);
    return n > 0 && n < cap;
}

bool wx_url_nws_points(int32_t lat, int32_t lon, char *out, int cap)
{
    char la[16], lo[16];
    wx_coord_text(lat, la, sizeof(la));
    wx_coord_text(lon, lo, sizeof(lo));
    int n = snprintf(out, (size_t)cap, "https://api.weather.gov/points/%s,%s", la, lo);
    return n > 0 && n < cap;
}

/* Keys are letters and digits: anything else would break the address. */
static bool key_ok(const char *key)
{
    if (!key[0]) {
        return false;
    }
    for (const char *p = key; *p; p++) {
        char c = *p;
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              c == '-' || c == '_')) {
            return false;
        }
    }
    return true;
}

bool wx_url_owm(bool forecast, int32_t lat, int32_t lon, const char *key, char *out, int cap)
{
    char la[16], lo[16];
    wx_coord_text(lat, la, sizeof(la));
    wx_coord_text(lon, lo, sizeof(lo));
    if (!key_ok(key)) {
        return false;
    }
    int n =
        snprintf(out, (size_t)cap,
                 "https://api.openweathermap.org/data/2.5/%s?lat=%s&lon=%s&units=metric&appid=%s",
                 forecast ? "forecast" : "weather", la, lo, key);
    return n > 0 && n < cap;
}

bool wx_url_pirate(int32_t lat, int32_t lon, const char *key, char *out, int cap)
{
    char la[16], lo[16];
    wx_coord_text(lat, la, sizeof(la));
    wx_coord_text(lon, lo, sizeof(lo));
    if (!key_ok(key)) {
        return false;
    }
    int n = snprintf(out, (size_t)cap,
                     "https://api.pirateweather.net/forecast/%s/%s,%s?units=si&exclude=minutely",
                     key, la, lo);
    return n > 0 && n < cap;
}

bool wx_url_nws_alerts(int32_t lat, int32_t lon, char *out, int cap)
{
    char la[16], lo[16];
    wx_coord_text(lat, la, sizeof(la));
    wx_coord_text(lon, lo, sizeof(lo));
    int n = snprintf(out, (size_t)cap, "https://api.weather.gov/alerts/active?point=%s,%s", la, lo);
    return n > 0 && n < cap;
}

bool wx_url_metalerts(int32_t lat, int32_t lon, char *out, int cap)
{
    char la[16], lo[16];
    wx_coord_text(lat, la, sizeof(la));
    wx_coord_text(lon, lo, sizeof(lo));
    int n = snprintf(
        out, (size_t)cap,
        "https://api.met.no/weatherapi/metalerts/2.0/current.json?lat=%s&lon=%s&lang=en", la, lo);
    return n > 0 && n < cap;
}

bool wx_in_norway(int32_t lat, int32_t lon)
{
    /* Mainland Norway and its coast: its eastern border, generously (a place just over
     * it asks for nothing more than an empty list); then Svalbard. */
    static const struct {
        int32_t lat_below, east;
    } border[] = {{591000, 120000}, {630000, 130000}, {650000, 150000}, {670000, 170000},
                  {685000, 195000}, {692000, 220000}, {720000, 330000}};
    if (lat >= 740000 && lat <= 815000) {
        return lon >= 30000 && lon <= 350000;
    }
    if (lat < 575000 || lon < 30000) {
        return false;
    }
    for (size_t i = 0; i < sizeof(border) / sizeof(border[0]); i++) {
        if (lat < border[i].lat_below) {
            return lon <= border[i].east;
        }
    }
    return false;
}

/* ---- Condition codes ---- */

wx_cond_t wx_cond_metno(const char *s)
{
    if (!s || !s[0]) {
        return WX_UNKNOWN;
    }
    if (strstr(s, "thunder")) {
        return WX_THUNDER;
    }
    if (strstr(s, "sleet")) {
        return WX_SLEET;
    }
    if (strstr(s, "snow")) {
        return WX_SNOW;
    }
    if (strstr(s, "rainshowers")) {
        return strncmp(s, "heavy", 5) == 0 ? WX_HEAVY_RAIN : WX_SHOWERS;
    }
    if (strncmp(s, "heavyrain", 9) == 0) {
        return WX_HEAVY_RAIN;
    }
    if (strncmp(s, "lightrain", 9) == 0) {
        return WX_DRIZZLE;
    }
    if (strncmp(s, "rain", 4) == 0) {
        return WX_RAIN;
    }
    if (strncmp(s, "fog", 3) == 0) {
        return WX_FOG;
    }
    if (strncmp(s, "partlycloudy", 12) == 0 || strncmp(s, "fair", 4) == 0) {
        return WX_PARTLY;
    }
    if (strncmp(s, "cloudy", 6) == 0) {
        return WX_CLOUDY;
    }
    if (strncmp(s, "clearsky", 8) == 0) {
        return WX_CLEAR;
    }
    return WX_UNKNOWN;
}

wx_cond_t wx_cond_nws_icon(const char *url)
{
    /* ".../icons/land/day/rain_showers,40/tsra,60?size=medium": the first code. */
    const char *p = url ? strstr(url, "/day/") : NULL;
    if (!p && url) {
        p = strstr(url, "/night/");
    }
    if (!p) {
        return WX_UNKNOWN;
    }
    p = strchr(p + 1, '/') + 1;
    char code[24];
    int n = 0;
    while (p[n] && p[n] != ',' && p[n] != '/' && p[n] != '?' && n < (int)sizeof(code) - 1) {
        code[n] = p[n];
        n++;
    }
    code[n] = '\0';
    static const struct {
        const char *code;
        wx_cond_t c;
    } map[] = {
        {"skc", WX_CLEAR},
        {"few", WX_CLEAR},
        {"sct", WX_PARTLY},
        {"bkn", WX_CLOUDY},
        {"ovc", WX_CLOUDY},
        {"wind_skc", WX_WIND},
        {"wind_few", WX_WIND},
        {"wind_sct", WX_WIND},
        {"wind_bkn", WX_WIND},
        {"wind_ovc", WX_WIND},
        {"snow", WX_SNOW},
        {"blizzard", WX_SNOW},
        {"rain_snow", WX_SLEET},
        {"rain_sleet", WX_SLEET},
        {"snow_sleet", WX_SLEET},
        {"sleet", WX_SLEET},
        {"fzra", WX_SLEET},
        {"rain_fzra", WX_SLEET},
        {"snow_fzra", WX_SLEET},
        {"rain", WX_RAIN},
        {"rain_showers", WX_SHOWERS},
        {"rain_showers_hi", WX_SHOWERS},
        {"tsra", WX_THUNDER},
        {"tsra_sct", WX_THUNDER},
        {"tsra_hi", WX_THUNDER},
        {"tornado", WX_THUNDER},
        {"hurricane", WX_THUNDER},
        {"tropical_storm", WX_THUNDER},
        {"fog", WX_FOG},
        {"haze", WX_FOG},
        {"smoke", WX_FOG},
        {"dust", WX_FOG},
        {"hot", WX_CLEAR},
        {"cold", WX_CLEAR},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++) {
        if (!strcmp(code, map[i].code)) {
            return map[i].c;
        }
    }
    return WX_UNKNOWN;
}

wx_cond_t wx_cond_owm(int id)
{
    if (id >= 200 && id < 300) {
        return WX_THUNDER;
    }
    if (id >= 300 && id < 400) {
        return WX_DRIZZLE;
    }
    if (id == 511) {
        return WX_SLEET;
    }
    if (id >= 502 && id <= 504) {
        return WX_HEAVY_RAIN;
    }
    if (id >= 520 && id < 600) {
        return WX_SHOWERS;
    }
    if (id >= 500 && id < 600) {
        return WX_RAIN;
    }
    if (id >= 611 && id <= 616) {
        return WX_SLEET;
    }
    if (id >= 600 && id < 700) {
        return WX_SNOW;
    }
    if (id == 771 || id == 781) {
        return WX_WIND;
    }
    if (id >= 700 && id < 800) {
        return WX_FOG;
    }
    if (id == 800) {
        return WX_CLEAR;
    }
    if (id == 801 || id == 802) {
        return WX_PARTLY;
    }
    if (id == 803 || id == 804) {
        return WX_CLOUDY;
    }
    return WX_UNKNOWN;
}

wx_cond_t wx_cond_pirate(const char *s)
{
    static const struct {
        const char *icon;
        wx_cond_t c;
    } map[] = {
        {"clear-day", WX_CLEAR},
        {"clear-night", WX_CLEAR},
        {"rain", WX_RAIN},
        {"snow", WX_SNOW},
        {"sleet", WX_SLEET},
        {"hail", WX_SLEET},
        {"wind", WX_WIND},
        {"fog", WX_FOG},
        {"cloudy", WX_CLOUDY},
        {"partly-cloudy-day", WX_PARTLY},
        {"partly-cloudy-night", WX_PARTLY},
        {"thunderstorm", WX_THUNDER},
    };
    for (size_t i = 0; s && i < sizeof(map) / sizeof(map[0]); i++) {
        if (!strcmp(s, map[i].icon)) {
            return map[i].c;
        }
    }
    return WX_UNKNOWN;
}

/* ---- Reading helpers ---- */

/* A number (with a fraction or not) scaled by 10^decimals; null and other types leave
 * *out alone. */
static void get_dec(json_t *j, int decimals, int16_t *out)
{
    if (json_peek(j) != JSON_NUM) {
        json_skip(j);
        return;
    }
    int32_t v;
    if (json_get_dec(j, decimals, &v)) {
        *out = (int16_t)(v > 32767 ? 32767 : v < -32767 ? -32767 : v);
    }
}

static void get_i64(json_t *j, int64_t *out)
{
    int32_t v = 0;
    if (json_peek(j) == JSON_NUM && json_get_dec(j, 0, &v)) {
        *out = v;
    } else if (json_peek(j) != JSON_NONE) {
        json_skip(j);
    }
}

static void get_str(json_t *j, char *out, size_t cap)
{
    if (json_peek(j) == JSON_STR) {
        json_get_str(j, out, cap);
    } else {
        json_skip(j);
    }
}

/* Goes into an object value: false (and skips it) if it is not one. */
static bool enter_obj(json_t *j)
{
    if (json_peek(j) != JSON_OBJ) {
        json_skip(j);
        return false;
    }
    return json_obj_begin(j);
}

static bool enter_arr(json_t *j)
{
    if (json_peek(j) != JSON_ARR) {
        json_skip(j);
        return false;
    }
    return json_arr_begin(j);
}

/* "2026-12-08T03:00:00Z" or "...-05:00" as UTC seconds; *local_day (if not NULL) gets
 * the date written in the string (the place's own date for NWS). 0 if not a time. */
static int64_t iso_time(const char *s, int32_t *local_day)
{
    int y, mo, d, h, mi, sec = 0;
    if (sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &sec) < 5) {
        return 0;
    }
    int32_t day = dt_days_from_civil(y, mo, d);
    if (local_day) {
        *local_day = day;
    }
    int64_t t = (int64_t)day * 86400 + h * 3600 + mi * 60 + sec;
    const char *z = s + 19;
    while (*z == '.' || (*z >= '0' && *z <= '9')) {
        z++; /* fractions of a second */
    }
    int oh, om;
    if ((*z == '+' || *z == '-') && sscanf(z + 1, "%2d:%2d", &oh, &om) == 2) {
        int off = oh * 3600 + om * 60;
        t -= *z == '+' ? off : -off;
    }
    return t;
}

static int32_t local_day_of(const tz_rule_t *tz, int64_t utc)
{
    return dt_day_of(tz ? tz_rule_local(tz, utc) : utc);
}

static int local_hour_of(const tz_rule_t *tz, int64_t utc)
{
    int64_t l = tz ? tz_rule_local(tz, utc) : utc;
    int64_t s = l % 86400;
    return (int)((s < 0 ? s + 86400 : s) / 3600);
}

/* Days being gathered from timed steps (MET Norway, OpenWeatherMap). */
typedef struct {
    int32_t day;
    int16_t hi, lo, pop;
    int32_t precip; /* tenths of mm, -1 none */
    int noon_dist;  /* hours between local noon and the step whose weather is used */
    uint8_t cond;
} acc_t;

typedef struct {
    acc_t d[DAYS_MAX];
    int n;
} accs_t;

static acc_t *acc_for(accs_t *a, int32_t day)
{
    for (int i = 0; i < a->n; i++) {
        if (a->d[i].day == day) {
            return &a->d[i];
        }
    }
    if (a->n == DAYS_MAX) {
        return NULL;
    }
    acc_t *x = &a->d[a->n++];
    x->day = day;
    x->hi = x->lo = x->pop = WX_NONE;
    x->precip = -1;
    x->noon_dist = 99;
    x->cond = WX_UNKNOWN;
    return x;
}

static void acc_temp(acc_t *x, int16_t t)
{
    if (t == WX_NONE) {
        return;
    }
    if (x->hi == WX_NONE || t > x->hi) {
        x->hi = t;
    }
    if (x->lo == WX_NONE || t < x->lo) {
        x->lo = t;
    }
}

static void acc_cond(acc_t *x, int hour, wx_cond_t c)
{
    int dist = abs(hour - 12);
    if (c != WX_UNKNOWN && dist < x->noon_dist) {
        x->noon_dist = dist;
        x->cond = (uint8_t)c;
    }
}

/* The gathered days from `first` on, into f (days sorted as they came: in time order). */
static void accs_out(const accs_t *a, int32_t first, wx_forecast_t *f)
{
    f->ndays = 0;
    for (int i = 0; i < a->n && f->ndays < WX_DAYS; i++) {
        const acc_t *x = &a->d[i];
        if (x->day < first) {
            continue;
        }
        wx_day_t *d = &f->days[f->ndays++];
        d->day = x->day;
        d->hi = x->hi;
        d->lo = x->lo;
        d->pop = x->pop;
        d->precip = x->precip < 0 ? WX_NONE : (int16_t)(x->precip > 32767 ? 32767 : x->precip);
        d->cond = x->cond;
        snprintf(d->text, sizeof(d->text), "%s", wx_cond_name(x->cond));
    }
}

/* Adds a step (in time order; later steps past WX_HOURS are dropped). */
static void hour_add(wx_forecast_t *f, int64_t t, int hours, int16_t temp, int16_t pop,
                     int16_t precip, wx_cond_t cond, bool night)
{
    if (f->nhours == WX_HOURS || cond == WX_UNKNOWN) {
        return;
    }
    wx_hour_t *h = &f->hours[f->nhours++];
    h->time = t;
    h->hours = (uint8_t)hours;
    h->temp = temp;
    h->pop = pop;
    h->precip = precip;
    h->cond = (uint8_t)cond;
    h->night = night;
}

/* ---- MET Norway ---- */

typedef struct {
    int64_t t;
    int16_t temp, hum, wind, dir;
    int16_t p1, p6; /* precipitation, tenths of mm */
    char s1[32], s6[32], s12[32];
    bool has1, has6;
} met_step_t;

/* {"summary":{"symbol_code":"..."},"details":{"precipitation_amount":0.0}} */
static void met_next(json_t *j, char *sym, size_t cap, int16_t *precip, bool *has)
{
    char key[32];
    if (!enter_obj(j)) {
        return;
    }
    *has = true;
    while (json_obj_key(j, key, sizeof(key))) {
        if (!strcmp(key, "summary") && enter_obj(j)) {
            while (json_obj_key(j, key, sizeof(key))) {
                if (!strcmp(key, "symbol_code")) {
                    get_str(j, sym, cap);
                } else {
                    json_skip(j);
                }
            }
        } else if (!strcmp(key, "details") && enter_obj(j)) {
            while (json_obj_key(j, key, sizeof(key))) {
                if (!strcmp(key, "precipitation_amount")) {
                    get_dec(j, 1, precip);
                } else {
                    json_skip(j);
                }
            }
        } else {
            json_skip(j);
        }
    }
}

static void met_step(json_t *j, met_step_t *s)
{
    char key[32], tbuf[32] = "";
    memset(s, 0, sizeof(*s));
    s->temp = s->hum = s->wind = s->dir = s->p1 = s->p6 = WX_NONE;
    if (!enter_obj(j)) {
        return;
    }
    while (json_obj_key(j, key, sizeof(key))) {
        if (!strcmp(key, "time")) {
            get_str(j, tbuf, sizeof(tbuf));
            s->t = iso_time(tbuf, NULL);
        } else if (!strcmp(key, "data") && enter_obj(j)) {
            while (json_obj_key(j, key, sizeof(key))) {
                if (!strcmp(key, "instant") && enter_obj(j)) {
                    while (json_obj_key(j, key, sizeof(key))) {
                        if (!strcmp(key, "details") && enter_obj(j)) {
                            while (json_obj_key(j, key, sizeof(key))) {
                                if (!strcmp(key, "air_temperature")) {
                                    get_dec(j, 1, &s->temp);
                                } else if (!strcmp(key, "relative_humidity")) {
                                    get_dec(j, 0, &s->hum);
                                } else if (!strcmp(key, "wind_speed")) {
                                    get_dec(j, 1, &s->wind);
                                } else if (!strcmp(key, "wind_from_direction")) {
                                    get_dec(j, 0, &s->dir);
                                } else {
                                    json_skip(j);
                                }
                            }
                        } else {
                            json_skip(j);
                        }
                    }
                } else if (!strcmp(key, "next_1_hours")) {
                    met_next(j, s->s1, sizeof(s->s1), &s->p1, &s->has1);
                } else if (!strcmp(key, "next_6_hours")) {
                    met_next(j, s->s6, sizeof(s->s6), &s->p6, &s->has6);
                } else if (!strcmp(key, "next_12_hours")) {
                    bool h12 = false;
                    int16_t none = 0;
                    met_next(j, s->s12, sizeof(s->s12), &none, &h12);
                } else {
                    json_skip(j);
                }
            }
        } else {
            json_skip(j);
        }
    }
}

bool wx_parse_metno(const char *json, int len, const tz_rule_t *tz, int64_t now, wx_forecast_t *f)
{
    wx_clear(f);
    json_t j;
    json_init(&j, json, (size_t)len);
    char key[32];
    accs_t acc = {.n = 0};
    int64_t best = -1;
    int steps = 0;
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (strcmp(key, "properties") != 0 || !enter_obj(&j)) {
            if (strcmp(key, "properties") != 0) {
                json_skip(&j);
            }
            continue;
        }
        while (json_obj_key(&j, key, sizeof(key))) {
            if (strcmp(key, "timeseries") != 0 || !enter_arr(&j)) {
                if (strcmp(key, "timeseries") != 0) {
                    json_skip(&j);
                }
                continue;
            }
            while (json_arr_next(&j)) {
                met_step_t s;
                met_step(&j, &s);
                if (!s.t || j.err) {
                    continue;
                }
                steps++;
                /* "now": the step closest to now */
                int64_t dist = s.t > now ? s.t - now : now - s.t;
                if (best < 0 || dist < best) {
                    best = dist;
                    f->time = s.t;
                    f->temp = s.temp;
                    f->humidity = s.hum;
                    f->wind = s.wind;
                    f->wind_dir = s.dir;
                    const char *sym = s.s1[0] ? s.s1 : s.s6[0] ? s.s6 : s.s12;
                    f->cond = (uint8_t)wx_cond_metno(sym);
                    f->night = strstr(sym, "_night") != NULL;
                    snprintf(f->text, sizeof(f->text), "%s", wx_cond_name(f->cond));
                }
                /* the steps, from the current hour: hourly while it has next_1_hours */
                if (s.t + 3600 > now && (s.s1[0] || s.s6[0])) {
                    const char *hs = s.s1[0] ? s.s1 : s.s6;
                    hour_add(f, s.t, s.s1[0] ? 1 : 6, s.temp, WX_NONE,
                             s.s1[0] ? (s.has1 ? s.p1 : WX_NONE) : (s.has6 ? s.p6 : WX_NONE),
                             wx_cond_metno(hs), strstr(hs, "_night") != NULL);
                }
                acc_t *x = acc_for(&acc, local_day_of(tz, s.t));
                if (!x) {
                    continue;
                }
                acc_temp(x, s.temp);
                int16_t p = s.has1 ? s.p1 : s.has6 ? s.p6 : WX_NONE;
                if (p != WX_NONE) {
                    x->precip = (x->precip < 0 ? 0 : x->precip) + p;
                }
                const char *sym = s.s6[0] ? s.s6 : s.s12[0] ? s.s12 : s.s1;
                acc_cond(x, local_hour_of(tz, s.t), wx_cond_metno(sym));
            }
        }
    }
    if (j.err || steps == 0) {
        return false;
    }
    accs_out(&acc, local_day_of(tz, now), f);
    return true;
}

/* ---- NWS ---- */

bool wx_parse_nws_points(const char *json, int len, char *forecast_url, char *hourly_url,
                         int url_cap, char *place, int place_cap)
{
    json_t j;
    json_init(&j, json, (size_t)len);
    char key[32], city[32] = "", state[8] = "";
    forecast_url[0] = hourly_url[0] = place[0] = '\0';
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (strcmp(key, "properties") != 0 || !enter_obj(&j)) {
            if (strcmp(key, "properties") != 0) {
                json_skip(&j);
            }
            continue;
        }
        while (json_obj_key(&j, key, sizeof(key))) {
            if (!strcmp(key, "forecast")) {
                get_str(&j, forecast_url, (size_t)url_cap);
            } else if (!strcmp(key, "forecastHourly")) {
                get_str(&j, hourly_url, (size_t)url_cap);
                if (strncmp(hourly_url, "https://", 8) != 0) {
                    hourly_url[0] = '\0';
                }
            } else if (!strcmp(key, "relativeLocation") && enter_obj(&j)) {
                while (json_obj_key(&j, key, sizeof(key))) {
                    if (!strcmp(key, "properties") && enter_obj(&j)) {
                        while (json_obj_key(&j, key, sizeof(key))) {
                            if (!strcmp(key, "city")) {
                                get_str(&j, city, sizeof(city));
                            } else if (!strcmp(key, "state")) {
                                get_str(&j, state, sizeof(state));
                            } else {
                                json_skip(&j);
                            }
                        }
                    } else {
                        json_skip(&j);
                    }
                }
            } else {
                json_skip(&j);
            }
        }
    }
    if (city[0]) {
        snprintf(place, (size_t)place_cap, "%s%s%s", city, state[0] ? ", " : "", state);
    }
    return !j.err && strncmp(forecast_url, "https://", 8) == 0;
}

static int16_t compass_deg(const char *s)
{
    static const char *const pts[16] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                        "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
    for (int i = 0; i < 16; i++) {
        if (!strcmp(s, pts[i])) {
            return (int16_t)(i * 225 / 10);
        }
    }
    return WX_NONE;
}

/* "8 to 18 mph" -> the last number, as tenths of m/s. */
static int16_t mph_text(const char *s)
{
    long last = -1;
    for (const char *p = s; *p;) {
        if (*p >= '0' && *p <= '9') {
            char *end;
            last = strtol(p, &end, 10);
            p = end;
        } else {
            p++;
        }
    }
    return last < 0 ? WX_NONE : (int16_t)((last * 44704 + 5000) / 10000);
}

static int16_t f_to_c10(int32_t f)
{
    int32_t v = (f - 32) * 50; /* tenths of °C times 9 */
    return (int16_t)(v >= 0 ? (v + 4) / 9 : (v - 4) / 9);
}

bool wx_parse_nws_forecast(const char *json, int len, wx_forecast_t *f)
{
    wx_clear(f);
    json_t j;
    json_init(&j, json, (size_t)len);
    char key[40];
    int periods = 0;
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (strcmp(key, "properties") != 0 || !enter_obj(&j)) {
            if (strcmp(key, "properties") != 0) {
                json_skip(&j);
            }
            continue;
        }
        while (json_obj_key(&j, key, sizeof(key))) {
            if (strcmp(key, "periods") != 0 || !enter_arr(&j)) {
                if (strcmp(key, "periods") != 0) {
                    json_skip(&j);
                }
                continue;
            }
            while (json_arr_next(&j)) {
                char start[40] = "", unit[4] = "F", wind[32] = "", dir[8] = "", icon[160] = "",
                     text[WX_TEXT] = "";
                bool day = true;
                int16_t temp = WX_NONE, pop = WX_NONE;
                if (!enter_obj(&j)) {
                    continue;
                }
                while (json_obj_key(&j, key, sizeof(key))) {
                    if (!strcmp(key, "startTime")) {
                        get_str(&j, start, sizeof(start));
                    } else if (!strcmp(key, "isDaytime")) {
                        if (json_peek(&j) == JSON_BOOL) {
                            json_get_bool(&j, &day);
                        } else {
                            json_skip(&j);
                        }
                    } else if (!strcmp(key, "temperature")) {
                        get_dec(&j, 0, &temp);
                    } else if (!strcmp(key, "temperatureUnit")) {
                        get_str(&j, unit, sizeof(unit));
                    } else if (!strcmp(key, "probabilityOfPrecipitation") && enter_obj(&j)) {
                        while (json_obj_key(&j, key, sizeof(key))) {
                            if (!strcmp(key, "value")) {
                                get_dec(&j, 0, &pop);
                            } else {
                                json_skip(&j);
                            }
                        }
                    } else if (!strcmp(key, "windSpeed")) {
                        get_str(&j, wind, sizeof(wind));
                    } else if (!strcmp(key, "windDirection")) {
                        get_str(&j, dir, sizeof(dir));
                    } else if (!strcmp(key, "icon")) {
                        get_str(&j, icon, sizeof(icon));
                    } else if (!strcmp(key, "shortForecast")) {
                        get_str(&j, text, sizeof(text));
                    } else {
                        json_skip(&j);
                    }
                }
                int32_t date;
                int64_t t = iso_time(start, &date);
                if (!t || j.err) {
                    continue;
                }
                int16_t c10 = temp == WX_NONE  ? WX_NONE
                              : unit[0] == 'C' ? temp * 10
                                               : f_to_c10(temp);
                wx_cond_t cond = wx_cond_nws_icon(icon);
                if (periods++ == 0) { /* "now": the period we are in */
                    f->time = t;
                    f->temp = c10;
                    f->cond = (uint8_t)cond;
                    f->night = !day;
                    f->wind = mph_text(wind);
                    f->wind_dir = compass_deg(dir);
                    snprintf(f->text, sizeof(f->text), "%s", text[0] ? text : wx_cond_name(cond));
                }
                wx_day_t *d = NULL;
                for (int i = 0; i < f->ndays; i++) {
                    if (f->days[i].day == date) {
                        d = &f->days[i];
                    }
                }
                if (!d) {
                    if (f->ndays == WX_DAYS) {
                        continue;
                    }
                    d = &f->days[f->ndays++];
                    d->day = date;
                }
                if (day || d->cond == WX_UNKNOWN) { /* the day's weather; tonight's if late */
                    d->cond = (uint8_t)cond;
                    snprintf(d->text, sizeof(d->text), "%s", text[0] ? text : wx_cond_name(cond));
                }
                if (day) {
                    d->hi = c10;
                } else {
                    d->lo = c10;
                }
                if (pop != WX_NONE && (d->pop == WX_NONE || pop > d->pop)) {
                    d->pop = pop;
                }
            }
        }
    }
    return !j.err && periods > 0;
}

bool wx_parse_nws_hourly(const char *json, int len, wx_forecast_t *f)
{
    json_t j;
    json_init(&j, json, (size_t)len);
    char key[40];
    int periods = 0;
    f->nhours = 0;
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (strcmp(key, "properties") != 0 || !enter_obj(&j)) {
            if (strcmp(key, "properties") != 0) {
                json_skip(&j);
            }
            continue;
        }
        while (json_obj_key(&j, key, sizeof(key))) {
            if (strcmp(key, "periods") != 0 || !enter_arr(&j)) {
                if (strcmp(key, "periods") != 0) {
                    json_skip(&j);
                }
                continue;
            }
            while (json_arr_next(&j)) {
                char start[40] = "", unit[4] = "F", icon[160] = "";
                bool day = true;
                int16_t temp = WX_NONE, pop = WX_NONE, hum = WX_NONE;
                if (!enter_obj(&j)) {
                    continue;
                }
                while (json_obj_key(&j, key, sizeof(key))) {
                    if (!strcmp(key, "startTime")) {
                        get_str(&j, start, sizeof(start));
                    } else if (!strcmp(key, "isDaytime")) {
                        if (json_peek(&j) == JSON_BOOL) {
                            json_get_bool(&j, &day);
                        } else {
                            json_skip(&j);
                        }
                    } else if (!strcmp(key, "temperature")) {
                        get_dec(&j, 0, &temp);
                    } else if (!strcmp(key, "temperatureUnit")) {
                        get_str(&j, unit, sizeof(unit));
                    } else if ((!strcmp(key, "probabilityOfPrecipitation") ||
                                !strcmp(key, "relativeHumidity")) &&
                               json_peek(&j) == JSON_OBJ) {
                        int16_t *dst = key[0] == 'p' ? &pop : &hum;
                        enter_obj(&j);
                        while (json_obj_key(&j, key, sizeof(key))) {
                            if (!strcmp(key, "value")) {
                                get_dec(&j, 0, dst);
                            } else {
                                json_skip(&j);
                            }
                        }
                    } else if (!strcmp(key, "icon")) {
                        get_str(&j, icon, sizeof(icon));
                    } else {
                        json_skip(&j);
                    }
                }
                int64_t t = iso_time(start, NULL);
                if (!t || j.err) {
                    continue;
                }
                if (periods++ == 0 && f->humidity == WX_NONE) {
                    f->humidity = hum;
                }
                int16_t c10 = temp == WX_NONE  ? WX_NONE
                              : unit[0] == 'C' ? temp * 10
                                               : f_to_c10(temp);
                hour_add(f, t, 1, c10, pop, WX_NONE, wx_cond_nws_icon(icon), !day);
            }
        }
    }
    return !j.err && periods > 0;
}

/* ---- Alerts ---- */

const char *wx_severity_name(wx_severity_t s)
{
    static const char *const names[] = {"", "Minor", "Moderate", "Severe", "Extreme"};
    return (unsigned)s < sizeof(names) / sizeof(names[0]) ? names[s] : "";
}

static wx_severity_t severity_of(const char *s)
{
    if (!strcmp(s, "Extreme")) {
        return WX_SEV_EXTREME;
    }
    if (!strcmp(s, "Severe")) {
        return WX_SEV_SEVERE;
    }
    if (!strcmp(s, "Moderate")) {
        return WX_SEV_MODERATE;
    }
    if (!strcmp(s, "Minor")) {
        return WX_SEV_MINOR;
    }
    return WX_SEV_UNKNOWN;
}

void wx_alert_add(wx_forecast_t *f, const wx_alert_t *a)
{
    int at = f->nalerts;
    while (at > 0 && f->alerts[at - 1].severity < a->severity) {
        at--;
    }
    if (at >= WX_ALERTS) {
        return; /* less severe than all those kept */
    }
    int last = f->nalerts < WX_ALERTS ? f->nalerts : WX_ALERTS - 1;
    memmove(&f->alerts[at + 1], &f->alerts[at], (size_t)(last - at) * sizeof(wx_alert_t));
    f->alerts[at] = *a;
    if (f->nalerts < WX_ALERTS) {
        f->nalerts++;
    }
}

/* Appends src to out[*n], cleaned (see wx_alert_text); false once out is full. */
static bool clean_append(char *out, int cap, int *n, const char *src)
{
    for (const char *p = src; *p; p++) {
        char c = *p;
        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            int nl = 0;
            while (*p == '\n' || *p == '\r' || *p == ' ') {
                nl += *p == '\n';
                p++;
            }
            p--;
            c = nl > 1 ? '\n' : ' ';
        } else if (c == '\t') {
            c = ' ';
        }
        if (*n > 0 && (c == ' ' || c == '\n') && (out[*n - 1] == ' ' || out[*n - 1] == '\n')) {
            if (c == '\n') {
                out[*n - 1] = '\n'; /* a paragraph wins over a space */
            }
            continue;
        }
        if (*n == 0 && (c == ' ' || c == '\n')) {
            continue;
        }
        if (*n >= cap - 1) {
            return false;
        }
        out[(*n)++] = c;
    }
    return true;
}

void wx_alert_text(char *out, int cap, const char *desc, const char *instr)
{
    int n = 0;
    bool fits = clean_append(out, cap, &n, desc ? desc : "");
    if (fits && instr && instr[0]) {
        while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\n')) {
            n--;
        }
        if (n > 0 && n < cap - 1) {
            out[n++] = '\n';
        }
        fits = clean_append(out, cap, &n, instr);
    }
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\n')) {
        n--;
    }
    if (!fits && cap > 4) {
        n = n > cap - 4 ? cap - 4 : n;
        while (n > 0 && ((unsigned char)out[n] & 0xC0) == 0x80) {
            n--; /* not inside a UTF-8 character */
        }
        memcpy(out + n, "...", 3);
        n += 3;
    }
    out[n] = '\0';
}

/* An alert being read: its texts are longer than the kept one until cleaned. */
typedef struct {
    wx_alert_t a;
    char desc[1600], instr[800];
} alert_in_t;

static void alert_done(wx_forecast_t *f, alert_in_t *in, int64_t now)
{
    if (!in->a.event[0] || (in->a.ends && in->a.ends <= now)) {
        return;
    }
    wx_alert_text(in->a.text, sizeof(in->a.text), in->desc, in->instr);
    wx_alert_add(f, &in->a);
}

bool wx_parse_nws_alerts(const char *json, int len, int64_t now, wx_forecast_t *f)
{
    json_t j;
    json_init(&j, json, (size_t)len);
    char key[32];
    bool features = false;
    f->nalerts = 0;
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (strcmp(key, "features") != 0 || !enter_arr(&j)) {
            if (strcmp(key, "features") != 0) {
                json_skip(&j);
            }
            continue;
        }
        features = true;
        while (json_arr_next(&j)) {
            if (!enter_obj(&j)) {
                continue;
            }
            alert_in_t in; /* 3.4 KB on the stack: the UI task's is 56 KB */
            memset(&in, 0, sizeof(in));
            bool use = true;
            while (json_obj_key(&j, key, sizeof(key))) {
                if (strcmp(key, "properties") != 0 || !enter_obj(&j)) {
                    if (strcmp(key, "properties") != 0) {
                        json_skip(&j);
                    }
                    continue;
                }
                char sev[16] = "", onset[40] = "", eff[40] = "", ends[40] = "", exp[40] = "",
                     status[16] = "", type[16] = "";
                while (json_obj_key(&j, key, sizeof(key))) {
                    if (!strcmp(key, "event")) {
                        get_str(&j, in.a.event, sizeof(in.a.event));
                    } else if (!strcmp(key, "areaDesc")) {
                        get_str(&j, in.a.area, sizeof(in.a.area));
                        char *semi = strchr(in.a.area, ';'); /* "A; B; C": the first */
                        if (semi) {
                            *semi = '\0';
                        }
                    } else if (!strcmp(key, "severity")) {
                        get_str(&j, sev, sizeof(sev));
                    } else if (!strcmp(key, "onset")) {
                        get_str(&j, onset, sizeof(onset));
                    } else if (!strcmp(key, "effective")) {
                        get_str(&j, eff, sizeof(eff));
                    } else if (!strcmp(key, "ends")) {
                        get_str(&j, ends, sizeof(ends));
                    } else if (!strcmp(key, "expires")) {
                        get_str(&j, exp, sizeof(exp));
                    } else if (!strcmp(key, "status")) {
                        get_str(&j, status, sizeof(status));
                    } else if (!strcmp(key, "messageType")) {
                        get_str(&j, type, sizeof(type));
                    } else if (!strcmp(key, "description")) {
                        get_str(&j, in.desc, sizeof(in.desc));
                    } else if (!strcmp(key, "instruction")) {
                        get_str(&j, in.instr, sizeof(in.instr));
                    } else {
                        json_skip(&j);
                    }
                }
                in.a.severity = (uint8_t)severity_of(sev);
                in.a.onset = iso_time(onset[0] ? onset : eff, NULL);
                in.a.ends = iso_time(ends[0] ? ends : exp, NULL);
                /* tests, exercises and cancellations are not shown */
                use = (!status[0] || !strcmp(status, "Actual")) && strcmp(type, "Cancel") != 0;
            }
            if (use && !j.err) {
                alert_done(f, &in, now);
            }
        }
    }
    return !j.err && features;
}

bool wx_parse_metalerts(const char *json, int len, int64_t now, wx_forecast_t *f)
{
    json_t j;
    json_init(&j, json, (size_t)len);
    char key[32];
    bool features = false;
    f->nalerts = 0;
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (strcmp(key, "features") != 0 || !enter_arr(&j)) {
            if (strcmp(key, "features") != 0) {
                json_skip(&j);
            }
            continue;
        }
        features = true;
        while (json_arr_next(&j)) {
            if (!enter_obj(&j)) {
                continue;
            }
            alert_in_t in;
            memset(&in, 0, sizeof(in));
            char name[32] = "", level[32] = "", sev[16] = "", ending[40] = "", status[16] = "";
            while (json_obj_key(&j, key, sizeof(key))) {
                if (!strcmp(key, "properties") && enter_obj(&j)) {
                    while (json_obj_key(&j, key, sizeof(key))) {
                        if (!strcmp(key, "eventAwarenessName")) {
                            get_str(&j, name, sizeof(name));
                        } else if (!strcmp(key, "awareness_level")) {
                            get_str(&j, level, sizeof(level)); /* "2; yellow; Moderate" */
                        } else if (!strcmp(key, "severity")) {
                            get_str(&j, sev, sizeof(sev));
                        } else if (!strcmp(key, "area")) {
                            get_str(&j, in.a.area, sizeof(in.a.area));
                        } else if (!strcmp(key, "eventEndingTime")) {
                            get_str(&j, ending, sizeof(ending));
                        } else if (!strcmp(key, "status")) {
                            get_str(&j, status, sizeof(status));
                        } else if (!strcmp(key, "description")) {
                            get_str(&j, in.desc, sizeof(in.desc));
                        } else if (!strcmp(key, "instruction")) {
                            get_str(&j, in.instr, sizeof(in.instr));
                        } else {
                            json_skip(&j);
                        }
                    }
                } else if (!strcmp(key, "when") && enter_obj(&j)) {
                    while (json_obj_key(&j, key, sizeof(key))) {
                        if (!strcmp(key, "interval") && enter_arr(&j)) {
                            int k = 0;
                            while (json_arr_next(&j)) {
                                char t[40] = "";
                                get_str(&j, t, sizeof(t));
                                if (k == 0) {
                                    in.a.onset = iso_time(t, NULL);
                                } else if (k == 1) {
                                    in.a.ends = iso_time(t, NULL);
                                }
                                k++;
                            }
                        } else {
                            json_skip(&j);
                        }
                    }
                } else {
                    json_skip(&j);
                }
            }
            if (j.err || (status[0] && strcmp(status, "Actual") != 0)) {
                continue;
            }
            /* "yellow" from the level; the event's name with it: "Snow, yellow level" */
            char colour[12] = "";
            const char *c1 = strchr(level, ';');
            if (c1) {
                sscanf(c1 + 1, " %11[a-z]", colour);
            }
            in.a.severity = (uint8_t)(!strcmp(colour, "red")      ? WX_SEV_EXTREME
                                      : !strcmp(colour, "orange") ? WX_SEV_SEVERE
                                      : !strcmp(colour, "yellow") ? WX_SEV_MODERATE
                                                                  : severity_of(sev));
            snprintf(in.a.event, sizeof(in.a.event), "%s%s%s%s", name[0] ? name : "Weather alert",
                     colour[0] ? ", " : "", colour, colour[0] ? " level" : "");
            if (!in.a.ends && ending[0]) {
                in.a.ends = iso_time(ending, NULL);
            }
            alert_done(f, &in, now);
        }
    }
    return !j.err && features;
}

/* ---- OpenWeatherMap ---- */

/* "weather":[{"id":500,"description":"light rain"}] */
static void owm_weather(json_t *j, int *id, char *text, size_t cap)
{
    char key[16];
    if (!enter_arr(j)) {
        return;
    }
    bool first = true;
    while (json_arr_next(j)) {
        if (!first || !enter_obj(j)) {
            json_skip(j);
            continue;
        }
        first = false;
        while (json_obj_key(j, key, sizeof(key))) {
            int16_t v = WX_NONE;
            if (!strcmp(key, "id")) {
                get_dec(j, 0, &v);
                *id = v;
            } else if (!strcmp(key, "description") && text) {
                get_str(j, text, cap);
            } else {
                json_skip(j);
            }
        }
    }
}

bool wx_parse_owm_weather(const char *json, int len, wx_forecast_t *f)
{
    json_t j;
    json_init(&j, json, (size_t)len);
    char key[16], text[WX_TEXT] = "", icon_dummy[4];
    int id = 0;
    (void)icon_dummy;
    if (!json_obj_begin(&j)) {
        return false;
    }
    bool have = false;
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "weather")) {
            owm_weather(&j, &id, text, sizeof(text));
        } else if (!strcmp(key, "main") && enter_obj(&j)) {
            while (json_obj_key(&j, key, sizeof(key))) {
                if (!strcmp(key, "temp")) {
                    get_dec(&j, 1, &f->temp);
                    have = true;
                } else if (!strcmp(key, "humidity")) {
                    get_dec(&j, 0, &f->humidity);
                } else {
                    json_skip(&j);
                }
            }
        } else if (!strcmp(key, "wind") && enter_obj(&j)) {
            while (json_obj_key(&j, key, sizeof(key))) {
                if (!strcmp(key, "speed")) {
                    get_dec(&j, 1, &f->wind);
                } else if (!strcmp(key, "deg")) {
                    get_dec(&j, 0, &f->wind_dir);
                } else {
                    json_skip(&j);
                }
            }
        } else if (!strcmp(key, "dt")) {
            get_i64(&j, &f->time);
        } else if (!strcmp(key, "name")) {
            get_str(&j, f->place, sizeof(f->place));
        } else {
            json_skip(&j);
        }
    }
    f->cond = (uint8_t)wx_cond_owm(id);
    if (text[0] >= 'a' && text[0] <= 'z') {
        text[0] = (char)(text[0] - 'a' + 'A'); /* "light rain" -> "Light rain" */
    }
    snprintf(f->text, sizeof(f->text), "%s", text[0] ? text : wx_cond_name(f->cond));
    return !j.err && have;
}

bool wx_parse_owm_forecast(const char *json, int len, const tz_rule_t *tz, wx_forecast_t *f)
{
    json_t j;
    json_init(&j, json, (size_t)len);
    char key[16];
    accs_t acc = {.n = 0};
    int steps = 0;
    int64_t first_t = 0;
    f->nhours = 0;
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (strcmp(key, "list") != 0 || !enter_arr(&j)) {
            if (strcmp(key, "list") != 0) {
                json_skip(&j);
            }
            continue;
        }
        while (json_arr_next(&j)) {
            int64_t t = 0;
            int16_t tmin = WX_NONE, tmax = WX_NONE, temp = WX_NONE, pop = WX_NONE, rain = WX_NONE,
                    snow = WX_NONE;
            int id = 0;
            char pod[4] = "";
            if (!enter_obj(&j)) {
                continue;
            }
            while (json_obj_key(&j, key, sizeof(key))) {
                if (!strcmp(key, "dt")) {
                    get_i64(&j, &t);
                } else if (!strcmp(key, "main") && enter_obj(&j)) {
                    while (json_obj_key(&j, key, sizeof(key))) {
                        if (!strcmp(key, "temp")) {
                            get_dec(&j, 1, &temp);
                        } else if (!strcmp(key, "temp_min")) {
                            get_dec(&j, 1, &tmin);
                        } else if (!strcmp(key, "temp_max")) {
                            get_dec(&j, 1, &tmax);
                        } else {
                            json_skip(&j);
                        }
                    }
                } else if (!strcmp(key, "weather")) {
                    owm_weather(&j, &id, NULL, 0);
                } else if (!strcmp(key, "pop")) {
                    get_dec(&j, 2, &pop);
                } else if (!strcmp(key, "sys") && enter_obj(&j)) {
                    while (json_obj_key(&j, key, sizeof(key))) {
                        if (!strcmp(key, "pod")) {
                            get_str(&j, pod, sizeof(pod)); /* "d" or "n" */
                        } else {
                            json_skip(&j);
                        }
                    }
                } else if ((!strcmp(key, "rain") || !strcmp(key, "snow")) &&
                           json_peek(&j) == JSON_OBJ) {
                    int16_t *dst = key[0] == 'r' ? &rain : &snow;
                    enter_obj(&j);
                    while (json_obj_key(&j, key, sizeof(key))) {
                        if (!strcmp(key, "3h")) {
                            get_dec(&j, 1, dst);
                        } else {
                            json_skip(&j);
                        }
                    }
                } else {
                    json_skip(&j);
                }
            }
            if (!t || j.err) {
                continue;
            }
            if (steps++ == 0) {
                first_t = t;
            }
            int32_t pr = (rain == WX_NONE ? 0 : rain) + (snow == WX_NONE ? 0 : snow);
            int hr = local_hour_of(tz, t);
            hour_add(f, t, 3, temp != WX_NONE ? temp : tmax, pop, (int16_t)pr, wx_cond_owm(id),
                     pod[0] ? pod[0] == 'n' : (hr < 6 || hr >= 18));
            acc_t *x = acc_for(&acc, local_day_of(tz, t));
            if (!x) {
                continue;
            }
            acc_temp(x, tmin);
            acc_temp(x, tmax);
            if (pop != WX_NONE && (x->pop == WX_NONE || pop > x->pop)) {
                x->pop = pop;
            }
            int32_t p = (rain == WX_NONE ? 0 : rain) + (snow == WX_NONE ? 0 : snow);
            x->precip = (x->precip < 0 ? 0 : x->precip) + p;
            acc_cond(x, local_hour_of(tz, t), wx_cond_owm(id));
        }
    }
    if (j.err || steps == 0) {
        return false;
    }
    accs_out(&acc, local_day_of(tz, first_t), f);
    return true;
}

/* ---- Pirate Weather ---- */

bool wx_parse_pirate(const char *json, int len, const tz_rule_t *tz, wx_forecast_t *f)
{
    wx_clear(f);
    json_t j;
    json_init(&j, json, (size_t)len);
    char key[24];
    bool have = false;
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "currently") && enter_obj(&j)) {
            char icon[24] = "";
            while (json_obj_key(&j, key, sizeof(key))) {
                if (!strcmp(key, "time")) {
                    get_i64(&j, &f->time);
                } else if (!strcmp(key, "summary")) {
                    get_str(&j, f->text, sizeof(f->text));
                } else if (!strcmp(key, "icon")) {
                    get_str(&j, icon, sizeof(icon));
                } else if (!strcmp(key, "temperature")) {
                    get_dec(&j, 1, &f->temp);
                    have = true;
                } else if (!strcmp(key, "humidity")) {
                    get_dec(&j, 2, &f->humidity);
                } else if (!strcmp(key, "windSpeed")) {
                    get_dec(&j, 1, &f->wind);
                } else if (!strcmp(key, "windBearing")) {
                    get_dec(&j, 0, &f->wind_dir);
                } else {
                    json_skip(&j);
                }
            }
            f->cond = (uint8_t)wx_cond_pirate(icon);
            f->night = strstr(icon, "night") != NULL;
        } else if (!strcmp(key, "hourly") && enter_obj(&j)) {
            while (json_obj_key(&j, key, sizeof(key))) {
                if (strcmp(key, "data") != 0 || !enter_arr(&j)) {
                    if (strcmp(key, "data") != 0) {
                        json_skip(&j);
                    }
                    continue;
                }
                while (json_arr_next(&j)) {
                    if (!enter_obj(&j)) {
                        continue;
                    }
                    int64_t t = 0;
                    int16_t temp = WX_NONE, pop = WX_NONE, rate = WX_NONE;
                    char icon[24] = "";
                    while (json_obj_key(&j, key, sizeof(key))) {
                        if (!strcmp(key, "time")) {
                            get_i64(&j, &t);
                        } else if (!strcmp(key, "icon")) {
                            get_str(&j, icon, sizeof(icon));
                        } else if (!strcmp(key, "temperature")) {
                            get_dec(&j, 1, &temp);
                        } else if (!strcmp(key, "precipProbability")) {
                            get_dec(&j, 2, &pop);
                        } else if (!strcmp(key, "precipIntensity")) {
                            get_dec(&j, 1, &rate); /* mm per hour: the hour's amount */
                        } else {
                            json_skip(&j);
                        }
                    }
                    if (t) {
                        hour_add(f, t, 1, temp, pop, rate, wx_cond_pirate(icon),
                                 strstr(icon, "night") != NULL);
                    }
                }
            }
        } else if (!strcmp(key, "alerts") && enter_arr(&j)) {
            /* [{"title","regions":[...],"severity":"warning","time","expires","description"}] */
            while (json_arr_next(&j)) {
                if (!enter_obj(&j)) {
                    continue;
                }
                alert_in_t in;
                memset(&in, 0, sizeof(in));
                char sev[16] = "";
                while (json_obj_key(&j, key, sizeof(key))) {
                    if (!strcmp(key, "title")) {
                        get_str(&j, in.a.event, sizeof(in.a.event));
                    } else if (!strcmp(key, "severity")) {
                        get_str(&j, sev, sizeof(sev));
                    } else if (!strcmp(key, "time")) {
                        get_i64(&j, &in.a.onset);
                    } else if (!strcmp(key, "expires")) {
                        get_i64(&j, &in.a.ends);
                    } else if (!strcmp(key, "description")) {
                        get_str(&j, in.desc, sizeof(in.desc));
                    } else if (!strcmp(key, "regions") && enter_arr(&j)) {
                        while (json_arr_next(&j)) {
                            char r[40] = "";
                            get_str(&j, r, sizeof(r));
                            size_t l = strlen(in.a.area);
                            snprintf(in.a.area + l, sizeof(in.a.area) - l, "%s%s", l ? "; " : "",
                                     r);
                        }
                    } else {
                        json_skip(&j);
                    }
                }
                for (char *q = sev; *q; q++) {
                    *q = (char)(*q >= 'A' && *q <= 'Z' ? *q - 'A' + 'a' : *q);
                }
                in.a.severity = (uint8_t)(!strcmp(sev, "warning")    ? WX_SEV_SEVERE
                                          : !strcmp(sev, "watch")    ? WX_SEV_MODERATE
                                          : !strcmp(sev, "advisory") ? WX_SEV_MINOR
                                                                     : WX_SEV_UNKNOWN);
                if (!j.err) {
                    alert_done(f, &in, f->time);
                }
            }
        } else if (!strcmp(key, "daily") && enter_obj(&j)) {
            while (json_obj_key(&j, key, sizeof(key))) {
                if (strcmp(key, "data") != 0 || !enter_arr(&j)) {
                    if (strcmp(key, "data") != 0) {
                        json_skip(&j);
                    }
                    continue;
                }
                while (json_arr_next(&j)) {
                    if (!enter_obj(&j)) {
                        continue;
                    }
                    wx_day_t d = {.hi = WX_NONE, .lo = WX_NONE, .pop = WX_NONE, .precip = WX_NONE};
                    int64_t t = 0;
                    char icon[24] = "";
                    while (json_obj_key(&j, key, sizeof(key))) {
                        if (!strcmp(key, "time")) {
                            get_i64(&j, &t);
                        } else if (!strcmp(key, "summary")) {
                            get_str(&j, d.text, sizeof(d.text));
                        } else if (!strcmp(key, "icon")) {
                            get_str(&j, icon, sizeof(icon));
                        } else if (!strcmp(key, "temperatureHigh")) {
                            get_dec(&j, 1, &d.hi);
                        } else if (!strcmp(key, "temperatureLow")) {
                            get_dec(&j, 1, &d.lo);
                        } else if (!strcmp(key, "precipProbability")) {
                            get_dec(&j, 2, &d.pop);
                        } else {
                            json_skip(&j);
                        }
                    }
                    if (!t || f->ndays == WX_DAYS) {
                        continue;
                    }
                    d.day = local_day_of(tz, t + 6 * 3600); /* its local midnight, safely inside */
                    d.cond = (uint8_t)wx_cond_pirate(icon);
                    if (!d.text[0]) {
                        snprintf(d.text, sizeof(d.text), "%s", wx_cond_name(d.cond));
                    }
                    f->days[f->ndays++] = d;
                }
            }
        } else {
            json_skip(&j);
        }
    }
    if (!f->text[0]) {
        snprintf(f->text, sizeof(f->text), "%s", wx_cond_name(f->cond));
    }
    return !j.err && have;
}

/* ---- Showing values ---- */

void wx_temp_text(int16_t c10, bool fahrenheit, char *out, int cap)
{
    if (c10 == WX_NONE) {
        snprintf(out, (size_t)cap, "--");
        return;
    }
    int32_t v = fahrenheit ? c10 * 9 / 5 + 320 : c10; /* tenths */
    int32_t whole = v >= 0 ? (v + 5) / 10 : (v - 5) / 10;
    snprintf(out, (size_t)cap, "%ld", (long)whole);
}

const char *wx_compass(int16_t deg)
{
    static const char *const pts[16] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                        "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
    if (deg == WX_NONE) {
        return "";
    }
    int d = ((deg % 360) + 360) % 360;
    return pts[((d * 10 + 112) / 225) % 16];
}
