/* test_wx.c — forecasts (os/wx.c): each service's answer in its documented shape (small
 * hand-written examples, not real downloads), condition codes, the addresses asked for,
 * and the values shown. */
#include <stdio.h>
#include <string.h>

#include "os/dt.h"
#include "os/cfg.h"
#include "os/evt.h"
#include "os/fs.h"
#include "os/weather.h"
#include "os/wx.h"
#include "weather_fake.h"
#include "os/wx_city.h"
#include "test.h"
#include "test_data.h"

static tz_rule_t g_ny; /* America/New_York */

/* 2026-12-08 00:00 UTC */
#define D8 ((int64_t)dt_days_from_civil(2026, 12, 8) * 86400)

static const char METNO[] =
    "{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[-74.01,40.71,10]},"
    "\"properties\":{\"meta\":{\"updated_at\":\"2026-12-08T01:17:32Z\",\"units\":{}},"
    "\"timeseries\":["
    /* 2026-12-08 03:00 UTC = Dec 7, 22:00 in New York */
    "{\"time\":\"2026-12-08T03:00:00Z\",\"data\":{\"instant\":{\"details\":{"
    "\"air_pressure_at_sea_level\":1016.8,\"air_temperature\":5.9,\"cloud_area_fraction\":3.1,"
    "\"relative_humidity\":54.1,\"wind_from_direction\":301.3,\"wind_speed\":5.1}},"
    "\"next_12_hours\":{\"summary\":{\"symbol_code\":\"clearsky_day\"},\"details\":{}},"
    "\"next_1_hours\":{\"summary\":{\"symbol_code\":\"clearsky_night\"},"
    "\"details\":{\"precipitation_amount\":0.0}},"
    "\"next_6_hours\":{\"summary\":{\"symbol_code\":\"clearsky_night\"},"
    "\"details\":{\"precipitation_amount\":0.0}}}},"
    /* Dec 8, 12:00 local (17:00 UTC): rain at noon */
    "{\"time\":\"2026-12-08T17:00:00Z\",\"data\":{\"instant\":{\"details\":{"
    "\"air_temperature\":9.4,\"relative_humidity\":80,\"wind_from_direction\":180,"
    "\"wind_speed\":3.0}},"
    "\"next_1_hours\":{\"summary\":{\"symbol_code\":\"rain\"},"
    "\"details\":{\"precipitation_amount\":1.2}},"
    "\"next_6_hours\":{\"summary\":{\"symbol_code\":\"lightrainshowers_day\"},"
    "\"details\":{\"precipitation_amount\":3.0}}}},"
    /* Dec 8, 20:00 local */
    "{\"time\":\"2026-12-09T01:00:00Z\",\"data\":{\"instant\":{\"details\":{"
    "\"air_temperature\":2.1}},"
    "\"next_1_hours\":{\"summary\":{\"symbol_code\":\"cloudy\"},"
    "\"details\":{\"precipitation_amount\":0.3}}}},"
    /* later, 6-hourly: Dec 9 07:00 and 13:00 local */
    "{\"time\":\"2026-12-09T12:00:00Z\",\"data\":{\"instant\":{\"details\":{"
    "\"air_temperature\":-1.5}},"
    "\"next_6_hours\":{\"summary\":{\"symbol_code\":\"snow\"},"
    "\"details\":{\"precipitation_amount\":2.5}}}},"
    "{\"time\":\"2026-12-09T18:00:00Z\",\"data\":{\"instant\":{\"details\":{"
    "\"air_temperature\":0.4}},"
    "\"next_6_hours\":{\"summary\":{\"symbol_code\":\"heavysleetshowersandthunder_day\"},"
    "\"details\":{\"precipitation_amount\":1.0}}}},"
    /* the last one has no next_* at all */
    "{\"time\":\"2026-12-17T12:00:00Z\",\"data\":{\"instant\":{\"details\":{"
    "\"air_temperature\":0.2}}}}"
    "]}}";

static void test_metno(void)
{
    wx_forecast_t f;
    int64_t now = D8 + 3 * 3600 + 600; /* 03:10 UTC */
    CHECK(wx_parse_metno(METNO, (int)strlen(METNO), &g_ny, now, &f));
    CHECK_EQ(f.temp, 59);
    CHECK_EQ(f.humidity, 54);
    CHECK_EQ(f.wind, 51);
    CHECK_EQ(f.wind_dir, 301);
    CHECK_EQ(f.cond, WX_CLEAR);
    CHECK(f.night);
    CHECK(!strcmp(f.text, "Clear"));
    /* Days in New York: Dec 7 (now), Dec 8, Dec 9, Dec 17 */
    CHECK_EQ(f.ndays, 4);
    CHECK_EQ(f.days[0].day, dt_days_from_civil(2026, 12, 7));
    CHECK_EQ(f.days[1].day, dt_days_from_civil(2026, 12, 8));
    CHECK_EQ(f.days[1].hi, 94);
    CHECK_EQ(f.days[1].lo, 21);
    CHECK_EQ(f.days[1].cond, WX_SHOWERS); /* the 6-hour symbol nearest noon */
    CHECK_EQ(f.days[1].precip, 15);       /* 1.2 + 0.3 (hourly steps) */
    CHECK_EQ(f.days[2].hi, 4);
    CHECK_EQ(f.days[2].lo, -15);
    CHECK_EQ(f.days[2].cond, WX_THUNDER); /* 13:00 is nearer noon than 07:00 */
    CHECK_EQ(f.days[2].precip, 35);
    CHECK_EQ(f.days[3].precip, WX_NONE);
    CHECK_EQ(f.days[0].pop, WX_NONE); /* MET Norway's compact form has no chances */

    /* "now" later in the day picks the noon step */
    CHECK(wx_parse_metno(METNO, (int)strlen(METNO), &g_ny, D8 + 16 * 3600, &f));
    CHECK_EQ(f.temp, 94);
    CHECK_EQ(f.cond, WX_RAIN);
    CHECK(!f.night);
    CHECK_EQ(f.days[0].day, dt_days_from_civil(2026, 12, 8));

    CHECK(!wx_parse_metno("{\"properties\":{\"timeseries\":[]}}", 33, &g_ny, now, &f));
    CHECK(!wx_parse_metno("<html>", 6, &g_ny, now, &f));
    CHECK(!wx_parse_metno(METNO, 200, &g_ny, now, &f)); /* cut short */
}

static const char POINTS[] =
    "{\"@context\":[],\"id\":\"https://api.weather.gov/points/40.71,-74.01\",\"type\":\"Feature\","
    "\"properties\":{\"cwa\":\"OKX\",\"gridId\":\"OKX\",\"gridX\":33,\"gridY\":42,"
    "\"forecast\":\"https://api.weather.gov/gridpoints/OKX/33,42/forecast\","
    "\"forecastHourly\":\"https://api.weather.gov/gridpoints/OKX/33,42/forecast/hourly\","
    "\"relativeLocation\":{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\","
    "\"coordinates\":[-73.94,40.66]},\"properties\":{\"city\":\"New York\",\"state\":\"NY\","
    "\"distance\":{\"unitCode\":\"wmoUnit:m\",\"value\":0}}},\"timeZone\":\"America/New_York\"}}";

static const char NWS[] =
    "{\"properties\":{\"units\":\"us\",\"periods\":["
    "{\"number\":1,\"name\":\"Tonight\",\"startTime\":\"2026-12-07T18:00:00-05:00\","
    "\"endTime\":\"2026-12-08T06:00:00-05:00\",\"isDaytime\":false,\"temperature\":42,"
    "\"temperatureUnit\":\"F\",\"temperatureTrend\":null,"
    "\"probabilityOfPrecipitation\":{\"unitCode\":\"wmoUnit:percent\",\"value\":null},"
    "\"windSpeed\":\"8 to 18 mph\",\"windDirection\":\"NW\","
    "\"icon\":\"https://api.weather.gov/icons/land/night/skc?size=medium\","
    "\"shortForecast\":\"Clear\",\"detailedForecast\":\"Clear. Low around 42.\"},"
    "{\"number\":2,\"name\":\"Tuesday\",\"startTime\":\"2026-12-08T06:00:00-05:00\","
    "\"isDaytime\":true,\"temperature\":50,\"temperatureUnit\":\"F\","
    "\"probabilityOfPrecipitation\":{\"value\":60},\"windSpeed\":\"10 mph\","
    "\"windDirection\":\"S\","
    "\"icon\":\"https://api.weather.gov/icons/land/day/rain_showers,60/tsra,40?size=medium\","
    "\"shortForecast\":\"Rain Showers Likely\"},"
    "{\"number\":3,\"name\":\"Tuesday Night\",\"startTime\":\"2026-12-08T18:00:00-05:00\","
    "\"isDaytime\":false,\"temperature\":28,\"temperatureUnit\":\"F\","
    "\"probabilityOfPrecipitation\":{\"value\":20},\"windSpeed\":\"5 mph\","
    "\"windDirection\":\"N\",\"icon\":\"https://api.weather.gov/icons/land/night/sn?size=medium\","
    "\"shortForecast\":\"Chance Snow\"}"
    "]}}";

static void test_nws(void)
{
    char url[160], place[40];
    CHECK(wx_parse_nws_points(POINTS, (int)strlen(POINTS), url, sizeof(url), place, sizeof(place)));
    CHECK(!strcmp(url, "https://api.weather.gov/gridpoints/OKX/33,42/forecast"));
    CHECK(!strcmp(place, "New York, NY"));
    /* outside the US: a problem document, no forecast address */
    static const char outside[] = "{\"correlationId\":\"x\",\"title\":\"Data Unavailable For "
                                  "Requested Point\",\"type\":\"https://api.weather.gov/problems/"
                                  "InvalidPoint\",\"status\":404}";
    CHECK(!wx_parse_nws_points(outside, (int)strlen(outside), url, sizeof(url), place,
                               sizeof(place)));

    wx_forecast_t f;
    CHECK(wx_parse_nws_forecast(NWS, (int)strlen(NWS), &f));
    CHECK_EQ(f.temp, 56); /* 42 F = 5.6 C */
    CHECK_EQ(f.cond, WX_CLEAR);
    CHECK(f.night);
    CHECK_EQ(f.wind, 80); /* 18 mph = 8.0 m/s */
    CHECK_EQ(f.wind_dir, 315);
    CHECK(!strcmp(f.text, "Clear"));
    CHECK_EQ((long long)f.time, (long long)(D8 - 3600)); /* 18:00 -05:00 = 23:00 UTC */
    CHECK_EQ(f.ndays, 2);
    CHECK_EQ(f.days[0].day, dt_days_from_civil(2026, 12, 7)); /* tonight only */
    CHECK_EQ(f.days[0].hi, WX_NONE);
    CHECK_EQ(f.days[0].lo, 56);
    CHECK_EQ(f.days[0].pop, WX_NONE);
    CHECK_EQ(f.days[1].hi, 100);          /* 50 F */
    CHECK_EQ(f.days[1].lo, -22);          /* 28 F = -2.2 C */
    CHECK_EQ(f.days[1].cond, WX_SHOWERS); /* the day's, not the night's */
    CHECK(!strcmp(f.days[1].text, "Rain Showers Likely"));
    CHECK_EQ(f.days[1].pop, 60);
    CHECK(!wx_parse_nws_forecast("{\"properties\":{\"periods\":[]}}", 30, &f));
}

static const char OWM_NOW[] =
    "{\"coord\":{\"lon\":-0.13,\"lat\":51.51},\"weather\":[{\"id\":501,\"main\":\"Rain\","
    "\"description\":\"moderate rain\",\"icon\":\"10d\"}],\"base\":\"stations\","
    "\"main\":{\"temp\":7.85,\"feels_like\":4.9,\"temp_min\":6.1,\"temp_max\":9,"
    "\"pressure\":1008,\"humidity\":87},\"visibility\":10000,\"wind\":{\"speed\":4.63,"
    "\"deg\":250},\"rain\":{\"1h\":1.2},\"clouds\":{\"all\":90},\"dt\":1796727600,"
    "\"sys\":{\"country\":\"GB\"},\"timezone\":0,\"id\":2643743,\"name\":\"London\",\"cod\":200}";

static const char OWM_FC[] =
    "{\"cod\":\"200\",\"message\":0,\"cnt\":3,\"list\":["
    "{\"dt\":1796727600,\"main\":{\"temp\":7.8,\"temp_min\":6.1,\"temp_max\":8.2},"
    "\"weather\":[{\"id\":501}],\"pop\":0.82,\"rain\":{\"3h\":2.31}},"
    "{\"dt\":1796738400,\"main\":{\"temp\":9.1,\"temp_min\":9.1,\"temp_max\":9.6},"
    "\"weather\":[{\"id\":803}],\"pop\":0.4},"
    "{\"dt\":1796824800,\"main\":{\"temp\":3.2,\"temp_min\":2.0,\"temp_max\":3.2},"
    "\"weather\":[{\"id\":601}],\"pop\":1,\"snow\":{\"3h\":4.0}}"
    "],\"city\":{\"id\":2643743,\"name\":\"London\",\"timezone\":0}}";

static void test_owm(void)
{
    wx_forecast_t f;
    wx_clear(&f);
    CHECK(wx_parse_owm_weather(OWM_NOW, (int)strlen(OWM_NOW), &f));
    CHECK_EQ(f.temp, 79);
    CHECK_EQ(f.humidity, 87);
    CHECK_EQ(f.wind, 46);
    CHECK_EQ(f.wind_dir, 250);
    CHECK_EQ(f.cond, WX_RAIN);
    CHECK(!strcmp(f.text, "Moderate rain"));
    CHECK(!strcmp(f.place, "London"));
    tz_rule_t utc = {0};
    CHECK(wx_parse_owm_forecast(OWM_FC, (int)strlen(OWM_FC), &utc, &f));
    CHECK_EQ(f.ndays, 2); /* Dec 8 (11:00, 14:00 UTC), Dec 9 */
    CHECK_EQ(f.days[0].hi, 96);
    CHECK_EQ(f.days[0].lo, 61);
    CHECK_EQ(f.days[0].pop, 82);
    CHECK_EQ(f.days[0].precip, 23);
    CHECK_EQ(f.days[0].cond, WX_RAIN); /* 11:00 is nearer noon than 14:00 */
    CHECK_EQ(f.days[1].cond, WX_SNOW);
    CHECK_EQ(f.days[1].pop, 100);
    CHECK_EQ(f.days[1].precip, 40);
    CHECK(!wx_parse_owm_weather("{\"cod\":401,\"message\":\"Invalid API key.\"}", 41, &f));
}

static const char PIRATE[] =
    "{\"latitude\":40.71,\"longitude\":-74.01,\"timezone\":\"America/New_York\",\"offset\":-5,"
    "\"currently\":{\"time\":1796700000,\"summary\":\"Clear\",\"icon\":\"clear-night\","
    "\"temperature\":5.2,\"humidity\":0.54,\"windSpeed\":5.1,\"windBearing\":300,"
    "\"precipProbability\":0},"
    "\"daily\":{\"summary\":\"x\",\"icon\":\"rain\",\"data\":["
    "{\"time\":1796619600,\"summary\":\"Clear throughout the day.\",\"icon\":\"clear-day\","
    "\"temperatureHigh\":8.1,\"temperatureLow\":3.0,\"precipProbability\":0.05},"
    "{\"time\":1796706000,\"summary\":\"Rain in the afternoon.\",\"icon\":\"rain\","
    "\"temperatureHigh\":10,\"temperatureLow\":-2.2,\"precipProbability\":0.7}"
    "]},\"flags\":{\"units\":\"si\"}}";

static void test_pirate(void)
{
    wx_forecast_t f;
    CHECK(wx_parse_pirate(PIRATE, (int)strlen(PIRATE), &g_ny, &f));
    CHECK_EQ(f.temp, 52);
    CHECK_EQ(f.humidity, 54);
    CHECK_EQ(f.cond, WX_CLEAR);
    CHECK(f.night);
    CHECK(!strcmp(f.text, "Clear"));
    CHECK_EQ(f.ndays, 2);
    CHECK_EQ(f.days[0].day, dt_days_from_civil(2026, 12, 7)); /* local midnight Dec 7 */
    CHECK_EQ(f.days[1].day, dt_days_from_civil(2026, 12, 8));
    CHECK_EQ(f.days[1].hi, 100);
    CHECK_EQ(f.days[1].lo, -22);
    CHECK_EQ(f.days[1].pop, 70);
    CHECK_EQ(f.days[1].cond, WX_RAIN);
    CHECK(!strcmp(f.days[1].text, "Rain in the afternoon."));
}

static void test_codes(void)
{
    CHECK_EQ(wx_cond_metno("clearsky_polartwilight"), WX_CLEAR);
    CHECK_EQ(wx_cond_metno("fair_night"), WX_PARTLY);
    CHECK_EQ(wx_cond_metno("heavyrainshowers_day"), WX_HEAVY_RAIN);
    CHECK_EQ(wx_cond_metno("lightrain"), WX_DRIZZLE);
    CHECK_EQ(wx_cond_metno("lightsnowshowers_night"), WX_SNOW);
    CHECK_EQ(wx_cond_metno("rainandthunder"), WX_THUNDER);
    CHECK_EQ(wx_cond_metno("fog"), WX_FOG);
    CHECK_EQ(wx_cond_metno(""), WX_UNKNOWN);
    CHECK_EQ(wx_cond_nws_icon("https://api.weather.gov/icons/land/day/bkn?size=small"), WX_CLOUDY);
    CHECK_EQ(wx_cond_nws_icon("https://api.weather.gov/icons/land/night/tsra_hi,30?size=x"),
             WX_THUNDER);
    CHECK_EQ(wx_cond_nws_icon("https://api.weather.gov/icons/land/day/rain_snow/snow,50"),
             WX_SLEET);
    CHECK_EQ(wx_cond_nws_icon("no icon"), WX_UNKNOWN);
    CHECK_EQ(wx_cond_owm(211), WX_THUNDER);
    CHECK_EQ(wx_cond_owm(521), WX_SHOWERS);
    CHECK_EQ(wx_cond_owm(611), WX_SLEET);
    CHECK_EQ(wx_cond_owm(741), WX_FOG);
    CHECK_EQ(wx_cond_owm(802), WX_PARTLY);
    CHECK_EQ(wx_cond_pirate("partly-cloudy-night"), WX_PARTLY);
    CHECK_EQ(wx_cond_pirate("tornado"), WX_UNKNOWN);
}

static void test_urls_and_text(void)
{
    char u[200], t[16];
    wx_coord_text(407128, t, sizeof(t));
    CHECK(!strcmp(t, "40.7128"));
    wx_coord_text(-740060, t, sizeof(t));
    CHECK(!strcmp(t, "-74.0060"));
    wx_coord_text(-5, t, sizeof(t));
    CHECK(!strcmp(t, "-0.0005"));
    CHECK(wx_url_metno(407128, -740060, u, sizeof(u)));
    CHECK(!strcmp(u, "https://api.met.no/weatherapi/locationforecast/2.0/compact?lat=40.7128&"
                     "lon=-74.0060"));
    CHECK(wx_url_nws_points(407128, -740060, u, sizeof(u)));
    CHECK(!strcmp(u, "https://api.weather.gov/points/40.7128,-74.0060"));
    CHECK(wx_url_owm(true, 515074, -1278, "abc123", u, sizeof(u)));
    CHECK(!strcmp(u, "https://api.openweathermap.org/data/2.5/forecast?lat=51.5074&lon=-0.1278&"
                     "units=metric&appid=abc123"));
    CHECK(!wx_url_owm(false, 0, 0, "bad key&x=1", u, sizeof(u)));
    CHECK(!wx_url_owm(false, 0, 0, "", u, sizeof(u)));
    CHECK(wx_url_pirate(407128, -740060, "KEY", u, sizeof(u)));
    CHECK(!strcmp(u, "https://api.pirateweather.net/forecast/KEY/40.7128,-74.0060?units=si&"
                     "exclude=minutely,hourly,alerts"));
    CHECK(!wx_url_metno(0, 0, u, 20));

    wx_temp_text(59, false, t, sizeof(t));
    CHECK(!strcmp(t, "6"));
    wx_temp_text(59, true, t, sizeof(t));
    CHECK(!strcmp(t, "43")); /* 42.6 F */
    wx_temp_text(-15, false, t, sizeof(t));
    CHECK(!strcmp(t, "-2"));
    wx_temp_text(WX_NONE, false, t, sizeof(t));
    CHECK(!strcmp(t, "--"));
    CHECK(!strcmp(wx_compass(0), "N"));
    CHECK(!strcmp(wx_compass(301), "WNW"));
    CHECK(!strcmp(wx_compass(350), "N"));
    CHECK(!strcmp(wx_compass(WX_NONE), ""));
    CHECK(wx_service_needs_key(WX_SVC_OWM) && !wx_service_needs_key(WX_SVC_NWS));
}

/* ---- The service (os/weather.c) against the simulator's servers (sim/weather_fake.c) ---- */

extern int g_fake_wifi_state;
extern int64_t g_fake_rtc;
static char g_buf[WEATHER_BUF];
static weather_t g_w;

static void cmd(const char *a, const char *b, const char *c)
{
    char *argv[3] = {(char *)a, (char *)b, (char *)c};
    const char *why;
    bool ok = weather_fake_command(c ? 3 : b ? 2 : 1, argv, &why);
    if (!ok) {
        printf("  %s\n", why);
    }
    CHECK(ok);
}

static weather_state_t pump(weather_t *w)
{
    for (int guard = 0; guard < 100000 && w->state == WEATHER_BUSY; guard++) {
        evt_t e;
        if (evt_poll(&e)) {
            weather_handle(w, &e);
        } else {
            weather_tick(w);
        }
    }
    return w->state;
}

static weather_state_t get(const char *tz_id, bool force)
{
    weather_place_t p;
    weather_place_city(wx_city_find(tz_id), &p);
    weather_refresh(&g_w, &p, force);
    return pump(&g_w);
}

static void test_service(void)
{
    char req[16];
    g_fake_rtc = D8 + 15 * 3600; /* 10:00 in New York */
    cfg_clear();
    weather_init(&g_w, g_buf, sizeof(g_buf));
    CHECK(!g_w.have);
    CHECK_EQ(get("America/New_York", false), WEATHER_FAILED);
    CHECK(!strcmp(g_w.error, "No weather service chosen"));

    weather_set_service(WX_SVC_METNO);
    CHECK(!weather_fahrenheit());
    g_fake_wifi_state = HAL_WIFI_READY;
    CHECK_EQ(get("America/New_York", false), WEATHER_FAILED);
    CHECK(!strcmp(g_w.error, "Wi-Fi is not connected"));
    g_fake_wifi_state = HAL_WIFI_CONNECTED;

    /* MET Norway */
    cmd("cond", "rain", NULL);
    cmd("temp", "10", NULL);
    CHECK_EQ(get("America/New_York", false), WEATHER_DONE);
    CHECK(g_w.have && g_w.from == WX_SVC_METNO);
    CHECK(!strcmp(g_w.place.name, "New York"));
    CHECK_EQ(g_w.f.cond, WX_RAIN);
    CHECK(g_w.f.temp > 30 && g_w.f.temp < 100);
    CHECK_EQ(g_w.f.ndays, WX_DAYS);
    CHECK_EQ(g_w.f.days[0].day, dt_days_from_civil(2026, 12, 8));
    CHECK_EQ(g_w.f.days[0].hi, 100);
    CHECK_EQ(g_w.f.days[1].cond, WX_RAIN); /* the fake's next days */
    CHECK_EQ(g_w.f.days[2].cond, WX_CLOUDY);
    CHECK(!g_w.note[0]);
    CHECK(g_w.expires == g_fake_rtc + 1800);
    CHECK(fs_exists(WEATHER_CACHE));
    cmd("requests", "api.met.no", "1");
    cmd("asked", "api.met.no", "User-Agent: Almanac/");
    /* not expired: the copy is used, even for Refresh just after */
    CHECK_EQ(get("America/New_York", true), WEATHER_DONE);
    cmd("requests", "api.met.no", "1");
    g_fake_rtc += 600;
    CHECK_EQ(get("America/New_York", false), WEATHER_DONE);
    cmd("requests", "api.met.no", "1");
    CHECK_EQ(get("America/New_York", true), WEATHER_DONE); /* Refresh asks */
    cmd("requests", "api.met.no", "2");
    cmd("asked", "api.met.no", "If-Modified-Since: Tue, 08 Dec 2026 15:00:00 GMT");
    g_fake_rtc += 3600; /* expired, and a newer model run: a new forecast */
    CHECK_EQ(get("America/New_York", false), WEATHER_DONE);
    cmd("requests", "api.met.no", "3");
    CHECK(!strcmp(g_w.last_modified, "Tue, 08 Dec 2026 16:00:00 GMT"));
    /* another place is always asked */
    CHECK_EQ(get("Europe/London", false), WEATHER_DONE);
    cmd("requests", "api.met.no", "4");
    CHECK(!strcmp(g_w.place.name, "London"));

    /* the copy on the card comes back */
    static weather_t w2;
    weather_init(&w2, g_buf, sizeof(g_buf));
    CHECK(w2.have && w2.from == WX_SVC_METNO);
    CHECK(!strcmp(w2.place.name, "London"));
    CHECK(!strcmp(w2.place.tz_id, "Europe/London"));
    CHECK_EQ(w2.f.ndays, g_w.f.ndays);
    CHECK_EQ(w2.f.days[3].hi, g_w.f.days[3].hi);
    CHECK(!strcmp(w2.f.days[3].text, g_w.f.days[3].text));
    CHECK_EQ(w2.f.temp, g_w.f.temp);
    CHECK(!strcmp(w2.last_modified, g_w.last_modified));
    CHECK(w2.expires == g_w.expires);

    /* NWS: points, then the forecast; °F by default */
    weather_set_service(WX_SVC_NWS);
    CHECK(weather_fahrenheit());
    cmd("reset-counts", NULL, NULL);
    CHECK_EQ(get("America/New_York", false), WEATHER_DONE);
    cmd("requests", "api.weather.gov", "2");
    cmd("asked", "api.weather.gov", "Accept: application/geo+json");
    CHECK(g_w.from == WX_SVC_NWS && !g_w.note[0]);
    CHECK(!strcmp(g_w.f.place, "New York, NY"));
    CHECK(!strcmp(g_w.place.name, "New York")); /* a chosen city keeps its name */
    CHECK(g_w.f.ndays >= 7);
    CHECK_EQ(g_w.f.cond, WX_RAIN);
    /* outside the US: MET Norway, with a note */
    CHECK_EQ(get("Europe/Paris", false), WEATHER_DONE);
    cmd("requests", "api.weather.gov", "3");
    cmd("requests", "api.met.no", "1");
    CHECK(g_w.from == WX_SVC_METNO);
    CHECK(!strcmp(g_w.note, "Outside the US: forecast from MET Norway"));
    weather_set_fahrenheit(false);
    CHECK(!weather_fahrenheit());

    /* GPS: the service's name for the place */
    weather_place_t here;
    weather_place_at(40.7, -74.0, &here);
    CHECK_EQ(here.lat, 407000);
    weather_refresh(&g_w, &here, false);
    CHECK_EQ(pump(&g_w), WEATHER_DONE);
    CHECK(!strcmp(g_w.place.name, "New York, NY"));

    /* keyed services */
    weather_set_service(WX_SVC_OWM);
    CHECK_EQ(get("Europe/London", false), WEATHER_FAILED);
    CHECK(!strcmp(g_w.error, "No OpenWeatherMap key set"));
    CHECK(g_w.have); /* the old forecast stays */
    weather_set_key(WX_SVC_OWM, " wrongkey ");
    weather_key(WX_SVC_OWM, req, sizeof(req));
    CHECK(!strcmp(req, "wrongkey"));
    CHECK_EQ(get("Europe/London", false), WEATHER_FAILED);
    CHECK(!strcmp(g_w.error, "The service refused the key"));
    weather_set_key(WX_SVC_OWM, "simkey");
    cmd("reset-counts", NULL, NULL);
    CHECK_EQ(get("Europe/London", false), WEATHER_DONE);
    cmd("requests", "api.openweathermap.org", "2");
    CHECK(g_w.from == WX_SVC_OWM);
    CHECK_EQ(g_w.f.cond, WX_RAIN);
    CHECK(g_w.f.ndays >= 5);
    CHECK_EQ(g_w.f.days[1].cond, WX_RAIN);
    weather_set_service(WX_SVC_PIRATE);
    weather_set_key(WX_SVC_PIRATE, "simkey");
    CHECK_EQ(get("Asia/Tokyo", false), WEATHER_DONE);
    CHECK(g_w.from == WX_SVC_PIRATE);
    CHECK_EQ(g_w.f.ndays, WX_DAYS);
    CHECK_EQ(g_w.f.days[0].day, dt_days_from_civil(2026, 12, 9)); /* 00:00 Dec 9 in Tokyo */
    CHECK_EQ(g_w.f.days[2].cond, WX_CLOUDY);

    /* a service that is down */
    cmd("down", "on", NULL);
    CHECK_EQ(get("Asia/Tokyo", false), WEATHER_FAILED);
    CHECK(!strcmp(g_w.error, "The service answered 503; try again later"));
    cmd("down", "off", NULL);
    g_fake_wifi_state = HAL_WIFI_OFF;
}

/* Every city in the time-zone table has a place, and the coordinates are sane. */
static void test_cities(void)
{
    for (int i = 0; i < tz_zone_count; i++) {
        if (!strcmp(tz_zones[i].id, "UTC")) {
            continue;
        }
        int c = wx_city_find(tz_zones[i].id);
        if (c < 0) {
            printf("  no coordinates for %s\n", tz_zones[i].id);
        }
        CHECK(c >= 0);
    }
    CHECK_EQ(wx_city_count, tz_zone_count - 1);
    for (int i = 0; i < wx_city_count; i++) {
        CHECK(wx_cities[i].lat >= -900000 && wx_cities[i].lat <= 900000);
        CHECK(wx_cities[i].lon >= -1800000 && wx_cities[i].lon <= 1800000);
    }
    CHECK_EQ(wx_city_find("UTC"), -1);
    CHECK(!strcmp(wx_cities[wx_city_find("America/New_York")].name, "New York"));
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    CHECK(tz_parse_posix("EST5EDT,M3.2.0,M11.1.0", &g_ny));
    test_metno();
    test_nws();
    test_owm();
    test_pirate();
    test_codes();
    test_urls_and_text();
    test_cities();
    test_service();
    TEST_MAIN_END();
}
