/*
 * weather_fake.c — the simulator's forecast servers (weather_fake.h).
 *
 * Each connection collects the request up to its blank line, answers in the service's
 * format (the shapes in tests/unit/test_wx.c, as the real services send them), and
 * closes, as "Connection: close" asks. The weather: today's condition and temperature
 * from the script (`weather cond`, `weather temp`), the next days from a fixed sequence
 * so every icon is seen. Local time at the place is guessed from its longitude.
 *
 * Scripts: `weather fake on|off`, `weather key OWM|PIRATE KEY` (the key the service
 * accepts), `weather cond NAME`, `weather temp C`, `weather down on|off` (503 for all),
 * `weather alert on|off` (a winter storm warning in the US, a yellow snow warning in
 * Norway, from the NWS, MetAlerts and Pirate Weather),
 * `weather requests HOST N`, `weather asked HOST TEXT...` (the last request to HOST holds
 * TEXT), `weather reset-counts`.
 */
#include "weather_fake.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"
#include "os/wx_city.h"

#define REQ_MAX  2048
#define RESP_MAX (60 * 1024) /* fits the simulated connection's 64 KB buffer */

enum { H_MET, H_NWS, H_OWM, H_PIRATE, H_COUNT };
static const char *const HOSTS[H_COUNT] = {"api.met.no", "api.weather.gov",
                                           "api.openweathermap.org", "api.pirateweather.net"};

enum {
    C_CLEAR,
    C_PARTLY,
    C_CLOUDY,
    C_FOG,
    C_DRIZZLE,
    C_RAIN,
    C_HEAVY,
    C_SHOWERS,
    C_SLEET,
    C_SNOW,
    C_THUNDER,
    C_WIND,
    C_COUNT
};
static const char *const COND_NAMES[C_COUNT] = {"clear",   "partly", "cloudy",  "fog",
                                                "drizzle", "rain",   "heavy",   "showers",
                                                "sleet",   "snow",   "thunder", "wind"};
static const char *const MET_SYM[C_COUNT] = {
    "clearsky",  "partlycloudy", "cloudy", "fog",  "lightrain",      "rain",
    "heavyrain", "rainshowers",  "sleet",  "snow", "rainandthunder", "cloudy"};
static const char *const NWS_ICON[C_COUNT] = {"skc",        "sct",  "ovc",  "fog",
                                              "rain",       "rain", "rain", "rain_showers",
                                              "rain_sleet", "snow", "tsra", "wind_skc"};
static const char *const NWS_TEXT[C_COUNT] = {
    "Sunny",      "Partly Sunny", "Cloudy", "Patchy Fog", "Drizzle",       "Rain",
    "Heavy Rain", "Rain Showers", "Sleet",  "Snow",       "Thunderstorms", "Windy"};
static const int OWM_ID[C_COUNT] = {800, 802, 804, 741, 300, 501, 502, 521, 611, 601, 211, 771};
static const char *const PIRATE_ICON[C_COUNT] = {
    "clear-day", "partly-cloudy-day", "cloudy", "fog", "rain", "rain", "rain", "rain", "sleet",
    "snow",      "thunderstorm",      "wind"};
/* Days after today */
static const int NEXT[9] = {C_RAIN,    C_CLOUDY, C_CLEAR,  C_SNOW, C_SHOWERS,
                            C_THUNDER, C_CLEAR,  C_PARTLY, C_FOG};
static const int DAY_DT[10] = {0, -3, -1, 2, -6, -2, 1, 3, 0, -1}; /* highs, from today's */

typedef struct {
    bool used;
    int h, host;
    char req[REQ_MAX];
    int len;
} fconn_t;

static fconn_t s_c[4];
static bool s_on = true, s_down, s_alert;
static int64_t s_alert_at; /* when `weather alert on` ran: its times stay put, as real alerts' do */
static int s_cond = C_PARTLY, s_temp = 8; /* °C, today's high */
static char s_key[H_COUNT][48] = {"", "", "simkey", "simkey"};
static int s_count[H_COUNT];
static char s_last[H_COUNT][REQ_MAX];
static char s_resp[RESP_MAX];
static int s_rn;

void weather_fake_reset(void)
{
    memset(s_c, 0, sizeof(s_c));
    s_on = true;
    s_down = false;
    s_alert = false;
    s_cond = C_PARTLY;
    s_temp = 8;
    strcpy(s_key[H_OWM], "simkey");
    strcpy(s_key[H_PIRATE], "simkey");
    memset(s_count, 0, sizeof(s_count));
    memset(s_last, 0, sizeof(s_last));
}

static int host_index(const char *host)
{
    for (int i = 0; i < H_COUNT; i++) {
        if (!strcmp(host, HOSTS[i])) {
            return i;
        }
    }
    return -1;
}

bool weather_fake_match(const char *host, uint16_t port)
{
    return s_on && port == 443 && host_index(host) >= 0;
}

int weather_fake_connect(int h, const char *host)
{
    for (int i = 0; i < 4; i++) {
        if (!s_c[i].used) {
            s_c[i] = (fconn_t){.used = true, .h = h, .host = host_index(host)};
            return HAL_NET_OK;
        }
    }
    return HAL_NET_E_BUSY;
}

void weather_fake_disconnect(int h)
{
    for (int i = 0; i < 4; i++) {
        if (s_c[i].used && s_c[i].h == h) {
            s_c[i].used = false;
        }
    }
}

/* ---- Building answers ---- */

static void put(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(s_resp + s_rn, (size_t)(RESP_MAX - s_rn), fmt, ap);
    va_end(ap);
    if (n > 0) {
        s_rn = s_rn + n < RESP_MAX ? s_rn + n : RESP_MAX - 1;
    }
}

static void iso(int64_t t, int off_h, char *out, int cap)
{
    dt_t d;
    dt_from_secs(t + off_h * 3600, &d);
    snprintf(out, (size_t)cap, "%04d-%02d-%02dT%02d:%02d:00%c%02d:00", d.year, d.month, d.day,
             d.hour, d.min, off_h < 0 ? '-' : '+', abs(off_h));
}

static void iso_z(int64_t t, char *out, int cap)
{
    dt_t d;
    dt_from_secs(t, &d);
    snprintf(out, (size_t)cap, "%04d-%02d-%02dT%02d:00:00Z", d.year, d.month, d.day, d.hour);
}

/* The weather on the place's local day `d` (0 = today) and hour. */
static int cond_of(int d)
{
    return d <= 0 ? s_cond : NEXT[(d - 1) % 9];
}

static double temp_at(int d, int hour)
{
    double hi = s_temp + DAY_DT[d < 0 ? 0 : d % 10], lo = hi - 7;
    return lo + (hi - lo) * (0.5 - 0.5 * cos((hour - 3) / 24.0 * 2 * M_PI)); /* top at 15:00 */
}

typedef struct {
    double lat, lon;
    int off;             /* hours from UTC, guessed from the longitude */
    int64_t now, today0; /* now, and today's local midnight (UTC seconds) */
} place_t;

static void place_of(double lat, double lon, place_t *p)
{
    p->lat = lat;
    p->lon = lon;
    p->off = (int)lround(lon / 15.0);
    p->now = hal_rtc_get();
    int64_t local = p->now + p->off * 3600;
    p->today0 = local - (local % 86400 + 86400) % 86400 - p->off * 3600;
}

static void local_of(const place_t *p, int64_t t, int *day, int *hour)
{
    int64_t s = t - p->today0;
    *day = (int)(s >= 0 ? s / 86400 : -1);
    *hour = (int)((s % 86400 + 86400) % 86400 / 3600);
}

static void header(int status, const char *type, const char *extra)
{
    static const char *reason[] = {"OK", "Not Modified", "Unauthorized", "Not Found",
                                   "Service Unavailable"};
    int r = status == 200 ? 0 : status == 304 ? 1 : status == 401 ? 2 : status == 404 ? 3 : 4;
    put("HTTP/1.1 %d %s\r\nContent-Type: %s\r\nConnection: close\r\n%s", status, reason[r], type,
        extra ? extra : "");
}

/* The body is put after a placeholder header; this writes the real one in front. */
static int s_body_at;
static void body_begin(void)
{
    s_body_at = s_rn;
}

static void finish(int h, int status, const char *type, const char *extra)
{
    static char body[RESP_MAX];
    int bn = s_rn - s_body_at;
    memcpy(body, s_resp + s_body_at, (size_t)bn);
    s_rn = 0;
    header(status, type, extra);
    put("Content-Length: %d\r\n\r\n", bn);
    memcpy(s_resp + s_rn, body, (size_t)bn);
    s_rn += bn;
    net_sim_deliver(h, s_resp, s_rn);
    net_sim_closed(h, 0);
}

static void met(int h, const place_t *p, const char *ims)
{
    /* Last-Modified: the hour's start, as MET Norway's model runs are less often */
    static char lm[40];
    dt_t d;
    int64_t mod = p->now - p->now % 3600;
    dt_from_secs(mod, &d);
    static const char *const wd[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const mo[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                     "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    snprintf(lm, sizeof(lm), "%s, %02d %s %04d %02d:%02d:%02d GMT",
             wd[dt_weekday(d.year, d.month, d.day)], d.day, mo[d.month - 1], d.year, d.hour, d.min,
             d.sec);
    char extra[160], exp[40];
    dt_t e;
    int64_t ex = p->now + 1800;
    dt_from_secs(ex, &e);
    snprintf(exp, sizeof(exp), "%s, %02d %s %04d %02d:%02d:%02d GMT",
             wd[dt_weekday(e.year, e.month, e.day)], e.day, mo[e.month - 1], e.year, e.hour, e.min,
             e.sec);
    snprintf(extra, sizeof(extra), "Last-Modified: %s\r\nExpires: %s\r\n", lm, exp);
    s_rn = 0;
    body_begin();
    if (ims && !strcmp(ims, lm)) {
        finish(h, 304, "application/json", extra);
        return;
    }
    put("{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[%.4f,%.4f,10]},"
        "\"properties\":{\"meta\":{\"updated_at\":\"x\",\"units\":{\"air_temperature\":"
        "\"celsius\"}},\"timeseries\":[",
        p->lon, p->lat);
    int64_t t0 = p->now - p->now % 3600;
    bool first = true;
    for (int64_t t = t0; t < t0 + 9 * 86400; t += (t < t0 + 48 * 3600) ? 3600 : 6 * 3600) {
        int day, hour;
        local_of(p, t, &day, &hour);
        char ts[32];
        iso_z(t, ts, sizeof(ts));
        int c = cond_of(day);
        const char *dn = hour >= 6 && hour < 18 ? "_day" : "_night";
        bool keep = c == C_CLOUDY || c == C_FOG || c == C_RAIN || c == C_HEAVY || c == C_SLEET ||
                    c == C_SNOW || c == C_DRIZZLE || c == C_WIND;
        double rain = (c == C_RAIN || c == C_SHOWERS) ? 0.8
                      : c == C_HEAVY                  ? 3.0
                      : c == C_DRIZZLE                ? 0.2
                      : c == C_SNOW || c == C_SLEET   ? 0.5
                      : c == C_THUNDER                ? 1.5
                                                      : 0;
        put("%s{\"time\":\"%s\",\"data\":{\"instant\":{\"details\":{\"air_pressure_at_sea_level\":"
            "1015.0,\"air_temperature\":%.1f,\"cloud_area_fraction\":40.0,\"relative_humidity\":"
            "%d.0,\"wind_from_direction\":%d.0,\"wind_speed\":%.1f}}",
            first ? "" : ",", ts, temp_at(day, hour), 55 + (c == C_RAIN) * 30, 270 - day * 20,
            c == C_WIND ? 11.0 : 3.4);
        if (t < t0 + 48 * 3600) {
            put(",\"next_1_hours\":{\"summary\":{\"symbol_code\":\"%s%s\"},\"details\":"
                "{\"precipitation_amount\":%.1f}}",
                MET_SYM[c], keep ? "" : dn, rain);
        }
        put(",\"next_6_hours\":{\"summary\":{\"symbol_code\":\"%s%s\"},\"details\":"
            "{\"precipitation_amount\":%.1f}}}}",
            MET_SYM[c], keep ? "" : dn, rain * 6);
        first = false;
    }
    put("]}}");
    finish(h, 200, "application/json", extra);
}

/* The built-in city nearest a place: the name the services give it here. */
static const char *nearest(double lat, double lon)
{
    int best = 0;
    double bd = 1e18;
    for (int i = 0; i < wx_city_count; i++) {
        double dl = wx_cities[i].lat / 1e4 - lat,
               dn = (wx_cities[i].lon / 1e4 - lon) * cos(lat * M_PI / 180);
        if (dl * dl + dn * dn < bd) {
            bd = dl * dl + dn * dn;
            best = i;
        }
    }
    return wx_cities[best].name;
}

static bool in_us(double lat, double lon)
{
    return (lat >= 24.5 && lat <= 49.0 && lon >= -125 && lon <= -66.9) ||
           (lat >= 51 && lat <= 72 && lon >= -170 && lon <= -129) ||       /* Alaska */
           (lat >= 18.5 && lat <= 22.5 && lon >= -160.5 && lon <= -154.5); /* Hawaii */
}

static void nws_points(int h, const place_t *p)
{
    s_rn = 0;
    body_begin();
    if (!in_us(p->lat, p->lon)) {
        put("{\"correlationId\":\"sim\",\"title\":\"Data Unavailable For Requested Point\","
            "\"type\":\"https://api.weather.gov/problems/InvalidPoint\",\"status\":404,"
            "\"detail\":\"Unable to provide data for requested point %.4f,%.4f\"}",
            p->lat, p->lon);
        finish(h, 404, "application/problem+json", NULL);
        return;
    }
    const char *city = nearest(p->lat, p->lon);
    static const struct {
        const char *city, *state;
    } states[] = {{"Honolulu", "HI"}, {"Anchorage", "AK"}, {"Los Angeles", "CA"}, {"Phoenix", "AZ"},
                  {"Denver", "CO"},   {"Chicago", "IL"},   {"New York", "NY"}};
    const char *state = "US";
    for (size_t i = 0; i < sizeof(states) / sizeof(states[0]); i++) {
        if (!strcmp(city, states[i].city)) {
            state = states[i].state;
        }
    }
    put("{\"id\":\"https://api.weather.gov/points/%.4f,%.4f\",\"type\":\"Feature\","
        "\"properties\":{\"cwa\":\"SIM\",\"forecast\":\"https://api.weather.gov/gridpoints/SIM/"
        "%d,%d/forecast\",\"forecastHourly\":\"https://api.weather.gov/gridpoints/SIM/%d,%d/"
        "forecast/hourly\",\"relativeLocation\":{\"type\":\"Feature\",\"properties\":{\"city\":"
        "\"%s\",\"state\":\"%s\"}},\"timeZone\":\"x\"}}",
        p->lat, p->lon, (int)(p->lat * 10), (int)(-p->lon * 10), (int)(p->lat * 10),
        (int)(-p->lon * 10), city, state);
    finish(h, 200, "application/geo+json", NULL);
}

static void nws_forecast(int h, double lat, double lon)
{
    place_t p;
    place_of(lat, lon, &p);
    s_rn = 0;
    body_begin();
    put("{\"properties\":{\"units\":\"us\",\"periods\":[");
    int day, hour;
    local_of(&p, p.now, &day, &hour);
    /* the current half day, then 13 more */
    bool daytime = hour >= 6 && hour < 18;
    int64_t start = p.today0 + (daytime ? 6 : hour < 6 ? -6 : 18) * 3600;
    for (int i = 0; i < 14; i++) {
        int64_t s = start + i * 12 * 3600;
        int d, hr;
        local_of(&p, s, &d, &hr);
        bool dayp = hr == 6;
        int c = cond_of(d);
        double tc = dayp ? temp_at(d, 15) : temp_at(d + 1, 3);
        int tf = (int)lround(tc * 9 / 5 + 32);
        char st[40], en[40];
        iso(s, p.off, st, sizeof(st));
        iso(s + 12 * 3600, p.off, en, sizeof(en));
        int pop = c == C_RAIN || c == C_HEAVY        ? 80
                  : c == C_SHOWERS || c == C_THUNDER ? 50
                  : c == C_SNOW || c == C_SLEET      ? 60
                                                     : 0;
        put("%s{\"number\":%d,\"name\":\"P%d\",\"startTime\":\"%s\",\"endTime\":\"%s\","
            "\"isDaytime\":%s,\"temperature\":%d,\"temperatureUnit\":\"F\","
            "\"probabilityOfPrecipitation\":{\"unitCode\":\"wmoUnit:percent\",\"value\":%s},"
            "\"windSpeed\":\"%d mph\",\"windDirection\":\"W\","
            "\"icon\":\"https://api.weather.gov/icons/land/%s/%s?size=medium\","
            "\"shortForecast\":\"%s\",\"detailedForecast\":\"x\"}",
            i ? "," : "", i + 1, i + 1, st, en, dayp ? "true" : "false", tf,
            pop ? (pop == 80   ? "80"
                   : pop == 60 ? "60"
                               : "50")
                : "null",
            c == C_WIND ? 25 : 8, dayp ? "day" : "night", NWS_ICON[c],
            (!dayp && c == C_CLEAR)    ? "Clear"
            : (!dayp && c == C_PARTLY) ? "Partly Cloudy"
                                       : NWS_TEXT[c]);
    }
    put("]}}");
    finish(h, 200, "application/geo+json", NULL);
}

/* The hourly forecast: 156 hours, as the NWS gives. */
static void nws_hourly(int h, double lat, double lon)
{
    place_t p;
    place_of(lat, lon, &p);
    s_rn = 0;
    body_begin();
    put("{\"properties\":{\"units\":\"us\",\"periods\":[");
    int64_t h0 = p.now - p.now % 3600;
    for (int i = 0; i < 156; i++) {
        int64_t t = h0 + i * 3600;
        int d, hr;
        local_of(&p, t, &d, &hr);
        int c = cond_of(d);
        bool day = hr >= 6 && hr < 18;
        char st[40];
        iso(t, p.off, st, sizeof(st));
        int pop = c == C_RAIN || c == C_HEAVY ? 70 : c == C_SNOW ? 50 : c == C_SHOWERS ? 30 : 0;
        put("%s{\"number\":%d,\"startTime\":\"%s\",\"isDaytime\":%s,\"temperature\":%d,"
            "\"temperatureUnit\":\"F\",\"probabilityOfPrecipitation\":{\"value\":%d},"
            "\"relativeHumidity\":{\"value\":%d},\"icon\":\"https://api.weather.gov/icons/land/"
            "%s/%s?size=small\",\"shortForecast\":\"%s\"}",
            i ? "," : "", i + 1, st, day ? "true" : "false",
            (int)lround(temp_at(d, hr) * 9 / 5 + 32), pop, 60 + (c == C_RAIN) * 25,
            day ? "day" : "night", NWS_ICON[c], NWS_TEXT[c]);
    }
    put("]}}");
    finish(h, 200, "application/geo+json", NULL);
}

static void nws_alerts(int h, double lat, double lon)
{
    place_t p;
    place_of(lat, lon, &p);
    s_rn = 0;
    body_begin();
    put("{\"type\":\"FeatureCollection\",\"features\":[");
    if (s_alert) {
        char on[40], en[40];
        iso(s_alert_at - 3600, p.off, on, sizeof(on));
        iso(s_alert_at + 30 * 3600, p.off, en, sizeof(en));
        put("{\"id\":\"sim\",\"type\":\"Feature\",\"geometry\":null,\"properties\":{"
            "\"areaDesc\":\"%s Metro\",\"onset\":\"%s\",\"ends\":\"%s\",\"expires\":\"%s\","
            "\"status\":\"Actual\",\"messageType\":\"Alert\",\"severity\":\"Severe\","
            "\"event\":\"Winter Storm Warning\",\"headline\":\"Winter Storm Warning issued\","
            "\"description\":\"* WHAT...Heavy snow expected. Total snow accumulations of\\n8 to "
            "12 inches.\\n\\n* WHERE...%s Metro.\\n\\n* WHEN...Until 6 PM tomorrow.\\n\\n"
            "* IMPACTS...Travel could be very difficult.\","
            "\"instruction\":\"If you must travel, keep an extra flashlight, food, and\\nwater "
            "in your vehicle in case of an emergency.\"}},",
            nearest(lat, lon), on, en, en, nearest(lat, lon));
        put("{\"id\":\"sim2\",\"type\":\"Feature\",\"geometry\":null,\"properties\":{"
            "\"areaDesc\":\"x\",\"status\":\"Test\",\"messageType\":\"Alert\",\"severity\":"
            "\"Minor\",\"event\":\"Test Message\",\"description\":\"x\",\"instruction\":null}}");
    }
    put("],\"title\":\"Current watches, warnings, and advisories\"}");
    finish(h, 200, "application/geo+json", NULL);
}

static void metalerts(int h, double lat, double lon)
{
    place_t p;
    place_of(lat, lon, &p);
    s_rn = 0;
    body_begin();
    put("{\"features\":[");
    if (s_alert) {
        char on[32], en[32];
        iso_z(s_alert_at - 3600, on, sizeof(on));
        iso_z(s_alert_at + 20 * 3600, en, sizeof(en));
        put("{\"geometry\":{\"coordinates\":[[[%.4f,%.4f]]],\"type\":\"Polygon\"},"
            "\"properties\":{\"area\":\"Parts of Eastern Norway\",\"awareness_level\":\"2; "
            "yellow; Moderate\",\"awareness_type\":\"3; Snow\",\"certainty\":\"Likely\","
            "\"description\":\"20-30 cm of snow is expected in 24 hours.\",\"event\":\"snow\","
            "\"eventAwarenessName\":\"Snow\",\"eventEndingTime\":\"%s\",\"geographicDomain\":"
            "\"land\",\"instruction\":\"Allow extra time for travel and driving. \","
            "\"severity\":\"Moderate\",\"status\":\"Actual\",\"title\":\"Snow, yellow level\","
            "\"type\":\"Alert\"},\"type\":\"Feature\",\"when\":{\"interval\":[\"%s\",\"%s\"]}}",
            lon, lat, en, on, en);
    }
    put("],\"lang\":\"en\",\"lastChange\":\"x\",\"type\":\"FeatureCollection\"}");
    finish(h, 200, "application/json", NULL);
}

static bool key_ok(int host, const char *given)
{
    return s_key[host][0] && !strcmp(given, s_key[host]);
}

static void unauthorized(int h, int host)
{
    s_rn = 0;
    body_begin();
    if (host == H_OWM) {
        put("{\"cod\":401,\"message\":\"Invalid API key. Please see https://openweathermap.org/"
            "faq#error401 for more info.\"}");
    } else {
        put("{\"message\":\"Forbidden\"}");
    }
    finish(h, 401, "application/json", NULL);
}

static void owm(int h, bool forecast, const place_t *p)
{
    s_rn = 0;
    body_begin();
    int day, hour;
    local_of(p, p->now, &day, &hour);
    if (!forecast) {
        int c = s_cond;
        put("{\"coord\":{\"lon\":%.4f,\"lat\":%.4f},\"weather\":[{\"id\":%d,\"main\":\"x\","
            "\"description\":\"%s\",\"icon\":\"01d\"}],\"main\":{\"temp\":%.2f,\"feels_like\":0,"
            "\"pressure\":1015,\"humidity\":%d},\"wind\":{\"speed\":%.2f,\"deg\":250},\"dt\":%lld,"
            "\"timezone\":%d,\"name\":\"%s\",\"cod\":200}",
            p->lon, p->lat, OWM_ID[c], c == C_PARTLY ? "scattered clouds" : COND_NAMES[c],
            temp_at(0, hour), 60, c == C_WIND ? 11.0 : 3.4, (long long)p->now, p->off * 3600,
            nearest(p->lat, p->lon));
        finish(h, 200, "application/json", NULL);
        return;
    }
    put("{\"cod\":\"200\",\"message\":0,\"cnt\":40,\"list\":[");
    int64_t t0 = p->now - p->now % 10800 + 10800;
    for (int i = 0; i < 40; i++) {
        int64_t t = t0 + i * 10800;
        int d, hr;
        local_of(p, t, &d, &hr);
        int c = cond_of(d);
        double tc = temp_at(d, hr);
        put("%s{\"dt\":%lld,\"main\":{\"temp\":%.2f,\"temp_min\":%.2f,\"temp_max\":%.2f},"
            "\"weather\":[{\"id\":%d}],\"sys\":{\"pod\":\"%s\"},\"pop\":%.2f%s}",
            i ? "," : "", (long long)t, tc, tc - 0.5, tc + 0.5, OWM_ID[c],
            hr >= 6 && hr < 18 ? "d" : "n",
            c == C_RAIN || c == C_HEAVY        ? 0.8
            : c == C_SHOWERS || c == C_THUNDER ? 0.5
                                               : 0.0,
            c == C_RAIN   ? ",\"rain\":{\"3h\":1.20}"
            : c == C_SNOW ? ",\"snow\":{\"3h\":0.80}"
                          : "");
    }
    put("],\"city\":{\"name\":\"%s\",\"timezone\":%d}}", nearest(p->lat, p->lon), p->off * 3600);
    finish(h, 200, "application/json", NULL);
}

static void pirate(int h, const place_t *p)
{
    s_rn = 0;
    body_begin();
    int day, hour;
    local_of(p, p->now, &day, &hour);
    put("{\"latitude\":%.4f,\"longitude\":%.4f,\"timezone\":\"x\",\"offset\":%d,"
        "\"currently\":{\"time\":%lld,\"summary\":\"%s\",\"icon\":\"%s\",\"temperature\":%.2f,"
        "\"humidity\":0.6,\"windSpeed\":%.2f,\"windBearing\":250,\"precipProbability\":0},"
        "\"daily\":{\"data\":[",
        p->lat, p->lon, p->off, (long long)p->now, NWS_TEXT[s_cond], PIRATE_ICON[s_cond],
        temp_at(0, hour), s_cond == C_WIND ? 11.0 : 3.4);
    for (int d = 0; d < 8; d++) {
        int c = cond_of(d);
        put("%s{\"time\":%lld,\"summary\":\"%s.\",\"icon\":\"%s\",\"temperatureHigh\":%.2f,"
            "\"temperatureLow\":%.2f,\"precipProbability\":%.2f}",
            d ? "," : "", (long long)(p->today0 + d * 86400), NWS_TEXT[c], PIRATE_ICON[c],
            temp_at(d, 15), temp_at(d + 1, 3), c == C_RAIN ? 0.8 : 0.1);
    }
    put("]},\"hourly\":{\"summary\":\"x\",\"icon\":\"x\",\"data\":[");
    int64_t h0 = p->now - p->now % 3600;
    for (int i = 0; i < 48; i++) {
        int d, hr;
        local_of(p, h0 + i * 3600, &d, &hr);
        int c = cond_of(d);
        bool night = hr < 6 || hr >= 18;
        const char *icon = !night          ? PIRATE_ICON[c]
                           : c == C_CLEAR  ? "clear-night"
                           : c == C_PARTLY ? "partly-cloudy-night"
                                           : PIRATE_ICON[c];
        put("%s{\"time\":%lld,\"summary\":\"x\",\"icon\":\"%s\",\"temperature\":%.2f,"
            "\"precipIntensity\":%.2f,\"precipProbability\":%.2f}",
            i ? "," : "", (long long)(h0 + i * 3600), icon, temp_at(d, hr), c == C_RAIN ? 0.8 : 0.0,
            c == C_RAIN ? 0.7 : 0.05);
    }
    put("]},\"alerts\":[");
    if (s_alert && in_us(p->lat, p->lon)) {
        put("{\"title\":\"Winter Storm Warning\",\"regions\":[\"%s\"],\"severity\":\"Warning\","
            "\"time\":%lld,\"expires\":%lld,\"description\":\"* WHAT...Heavy snow. Total "
            "snow\\naccumulations of 8 to 12 inches.\\n\\n* WHEN...Until 6 PM tomorrow.\","
            "\"uri\":\"https://alerts.weather.gov\"}",
            nearest(p->lat, p->lon), (long long)(s_alert_at - 3600),
            (long long)(s_alert_at + 30 * 3600));
    }
    put("],\"flags\":{\"units\":\"si\"}}");
    finish(h, 200, "application/json", NULL);
}

/* "lat=40.7128&lon=-74.0060" style or "40.7128,-74.0060" */
static bool coords(const char *s, double *lat, double *lon)
{
    const char *a = strstr(s, "lat="), *b = strstr(s, "lon=");
    if (a && b) {
        *lat = atof(a + 4);
        *lon = atof(b + 4);
        return true;
    }
    return sscanf(s, "%lf,%lf", lat, lon) == 2;
}

static void answer(fconn_t *c)
{
    char path[512] = "", ims[48] = "";
    sscanf(c->req, "GET %511s", path);
    const char *im = strstr(c->req, "\r\nIf-Modified-Since: ");
    if (im) {
        sscanf(im + 21, "%47[^\r]", ims);
    }
    s_count[c->host]++;
    snprintf(s_last[c->host], sizeof(s_last[0]), "%s", c->req);
    if (s_down) {
        s_rn = 0;
        body_begin();
        put("Service Unavailable");
        finish(c->h, 503, "text/plain", NULL);
        return;
    }
    double lat = 0, lon = 0;
    place_t p;
    switch (c->host) {
    case H_MET:
        if (!coords(path, &lat, &lon)) {
            break;
        }
        if (strstr(path, "/metalerts/")) {
            metalerts(c->h, lat, lon);
            return;
        }
        place_of(lat, lon, &p);
        met(c->h, &p, ims[0] ? ims : NULL);
        return;
    case H_NWS:
        if (!strncmp(path, "/points/", 8) && coords(path + 8, &lat, &lon)) {
            place_of(lat, lon, &p);
            nws_points(c->h, &p);
            return;
        }
        if (!strncmp(path, "/gridpoints/SIM/", 16)) {
            int gx, gy;
            if (sscanf(path + 16, "%d,%d", &gx, &gy) == 2) {
                if (strstr(path, "/forecast/hourly")) {
                    nws_hourly(c->h, gx / 10.0, -gy / 10.0);
                } else {
                    nws_forecast(c->h, gx / 10.0, -gy / 10.0);
                }
                return;
            }
        }
        if (!strncmp(path, "/alerts/active?point=", 21) && coords(path + 21, &lat, &lon)) {
            nws_alerts(c->h, lat, lon);
            return;
        }
        break;
    case H_OWM: {
        const char *k = strstr(path, "appid=");
        char key[64] = "";
        if (k) {
            sscanf(k + 6, "%63[^&]", key);
        }
        if (!key_ok(H_OWM, key)) {
            unauthorized(c->h, H_OWM);
            return;
        }
        if (coords(path, &lat, &lon)) {
            place_of(lat, lon, &p);
            owm(c->h, strstr(path, "/forecast?") != NULL, &p);
            return;
        }
        break;
    }
    case H_PIRATE: {
        char key[64] = "", rest[64] = "";
        if (sscanf(path, "/forecast/%63[^/]/%63[^?]", key, rest) == 2) {
            if (!key_ok(H_PIRATE, key)) {
                unauthorized(c->h, H_PIRATE);
                return;
            }
            if (coords(rest, &lat, &lon)) {
                place_of(lat, lon, &p);
                pirate(c->h, &p);
                return;
            }
        }
        break;
    }
    default:
        break;
    }
    s_rn = 0;
    body_begin();
    put("Not Found");
    finish(c->h, 404, "text/plain", NULL);
}

void weather_fake_recv(int h, const void *data, int len)
{
    for (int i = 0; i < 4; i++) {
        fconn_t *c = &s_c[i];
        if (!c->used || c->h != h) {
            continue;
        }
        int n = len < REQ_MAX - 1 - c->len ? len : REQ_MAX - 1 - c->len;
        memcpy(c->req + c->len, data, (size_t)n);
        c->len += n;
        c->req[c->len] = '\0';
        if (strstr(c->req, "\r\n\r\n")) {
            answer(c);
        }
        return;
    }
}

/* ---- Scripts ---- */

bool weather_fake_command(int argc, char **argv, const char **why)
{
    static char msg[200];
    *why = msg;
    const char *c = argv[0];
    if (!strcmp(c, "fake") && argc == 2) {
        s_on = !strcmp(argv[1], "on");
        return true;
    }
    if (!strcmp(c, "down") && argc == 2) {
        s_down = !strcmp(argv[1], "on");
        return true;
    }
    if (!strcmp(c, "alert") && argc == 2) {
        s_alert = !strcmp(argv[1], "on");
        s_alert_at = hal_rtc_get();
        return true;
    }
    if (!strcmp(c, "key") && argc == 3) {
        int host = !strcmp(argv[1], "owm") ? H_OWM : !strcmp(argv[1], "pirate") ? H_PIRATE : -1;
        if (host < 0) {
            snprintf(msg, sizeof(msg), "weather key: owm|pirate KEY");
            return false;
        }
        snprintf(s_key[host], sizeof(s_key[0]), "%s", argv[2]);
        return true;
    }
    if (!strcmp(c, "cond") && argc == 2) {
        for (int i = 0; i < C_COUNT; i++) {
            if (!strcmp(argv[1], COND_NAMES[i])) {
                s_cond = i;
                return true;
            }
        }
        snprintf(msg, sizeof(msg),
                 "weather cond: clear|partly|cloudy|fog|drizzle|rain|heavy|"
                 "showers|sleet|snow|thunder|wind");
        return false;
    }
    if (!strcmp(c, "temp") && argc == 2) {
        s_temp = atoi(argv[1]);
        return true;
    }
    if (!strcmp(c, "reset-counts") && argc == 1) {
        memset(s_count, 0, sizeof(s_count));
        return true;
    }
    if ((!strcmp(c, "requests") && argc == 3) || (!strcmp(c, "asked") && argc >= 3)) {
        int host = host_index(argv[1]);
        if (host < 0) {
            snprintf(msg, sizeof(msg), "weather %s: unknown host %s", c, argv[1]);
            return false;
        }
        if (c[0] == 'r') {
            if (s_count[host] != atoi(argv[2])) {
                snprintf(msg, sizeof(msg), "weather requests: %d to %s", s_count[host], argv[1]);
                return false;
            }
            return true;
        }
        char want[256] = "";
        for (int i = 2; i < argc; i++) {
            snprintf(want + strlen(want), sizeof(want) - strlen(want), "%s%s", i > 2 ? " " : "",
                     argv[i]);
        }
        if (!strstr(s_last[host], want)) {
            snprintf(msg, sizeof(msg), "weather asked: the last request to %s has no \"%.60s\"",
                     argv[1], want);
            return false;
        }
        return true;
    }
    snprintf(msg, sizeof(msg), "weather: unknown command '%s'", c);
    return false;
}
