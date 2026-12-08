/*
 * wx.h — forecasts (docs/weather.md): one model for every service, and the parsers that
 * turn each service's answer into it. Pure code (no network, no UI): the Weather service
 * (os/weather.c) fetches, these read.
 *
 * Services: MET Norway (Locationforecast 2.0 compact, worldwide, no key), the US National
 * Weather Service (api.weather.gov: /points, then its forecast; the US only, no key),
 * and two that need the user's own key: OpenWeatherMap (2.5 weather + forecast) and
 * Pirate Weather (Dark Sky style /forecast).
 *
 * Temperatures are kept in tenths of a degree Celsius, wind in tenths of m/s, rain in
 * tenths of mm; WX_NONE when a service does not give a value. Days are the location's
 * own calendar days (its time zone rule is passed in).
 *
 * Besides the days: the steps the service gives (hourly for MET Norway's first ~2 days,
 * the NWS and Pirate Weather, then MET Norway's 6-hourly ones; OpenWeatherMap's 3-hourly),
 * and the weather alerts in force (the NWS, MET Norway's MetAlerts for Norway, Pirate
 * Weather's; OpenWeatherMap 2.5 has none).
 */
#ifndef PDA_OS_WX_H
#define PDA_OS_WX_H

#include <stdbool.h>
#include <stdint.h>

#include "os/tz.h"

typedef enum {
    WX_SVC_NONE = 0, /* not chosen yet: Weather asks on its first run */
    WX_SVC_METNO,
    WX_SVC_NWS,
    WX_SVC_OWM,    /* needs a key */
    WX_SVC_PIRATE, /* needs a key */
    WX_SVC_COUNT
} wx_service_t;

typedef enum {
    WX_UNKNOWN,
    WX_CLEAR,
    WX_PARTLY,
    WX_CLOUDY,
    WX_FOG,
    WX_DRIZZLE,
    WX_RAIN,
    WX_HEAVY_RAIN,
    WX_SHOWERS,
    WX_SLEET,
    WX_SNOW,
    WX_THUNDER,
    WX_WIND,
    WX_COND_COUNT
} wx_cond_t;

#define WX_NONE       INT16_MIN
#define WX_DAYS       7
#define WX_TEXT       40
#define WX_PLACE      40
#define WX_HOURS      96  /* steps kept: 4 days of hours */
#define WX_ALERTS     4   /* the most severe are kept */
#define WX_ALERT_TEXT 900 /* description, then what to do; cut with "..." */

typedef struct {
    int32_t day;    /* days since 1970-01-01 in the location's calendar */
    int16_t hi, lo; /* tenths of °C, or WX_NONE */
    int16_t pop;    /* chance of rain or snow, %, or WX_NONE */
    int16_t precip; /* tenths of mm, or WX_NONE */
    uint8_t cond;   /* wx_cond_t */
    char text[WX_TEXT];
} wx_day_t;

/* A step of the forecast: from `time`, for `hours` hours (1, 3 or 6). */
typedef struct {
    int64_t time;   /* UTC */
    int16_t temp;   /* tenths of °C (at its start) */
    int16_t pop;    /* %, or WX_NONE */
    int16_t precip; /* tenths of mm over the step, or WX_NONE */
    uint8_t cond;   /* wx_cond_t */
    uint8_t hours;
    bool night;
} wx_hour_t;

typedef enum {
    WX_SEV_UNKNOWN,
    WX_SEV_MINOR,    /* NWS advisories; Pirate Weather's "advisory" */
    WX_SEV_MODERATE, /* MET Norway's yellow; watches */
    WX_SEV_SEVERE,   /* orange; warnings */
    WX_SEV_EXTREME,  /* red */
} wx_severity_t;

typedef struct {
    char event[48];      /* "Winter Storm Warning", "Snow, yellow level" */
    char area[64];       /* where, as the service says it, or "" */
    uint8_t severity;    /* wx_severity_t */
    int64_t onset, ends; /* UTC; 0 if not given */
    char text[WX_ALERT_TEXT];
} wx_alert_t;

typedef struct {
    int64_t time;     /* when the "now" values are for (UTC), 0 if unknown */
    int16_t temp;     /* tenths of °C */
    int16_t humidity; /* % */
    int16_t wind;     /* tenths of m/s */
    int16_t wind_dir; /* degrees it comes from, or WX_NONE */
    uint8_t cond;
    bool night;
    char text[WX_TEXT];
    wx_day_t days[WX_DAYS];
    int ndays;
    char place[WX_PLACE];      /* the service's name for the place ("New York, NY"), or "" */
    wx_hour_t hours[WX_HOURS]; /* in time order, from the current hour */
    int nhours;
    wx_alert_t alerts[WX_ALERTS]; /* the most severe first */
    int nalerts;
} wx_forecast_t;

/* Clears f: no values, no days. */
void wx_clear(wx_forecast_t *f);

/* ---- Services ---- */

const char *wx_service_name(wx_service_t s);   /* "MET Norway" */
const char *wx_service_credit(wx_service_t s); /* the line shown under its forecasts */
bool wx_service_needs_key(wx_service_t s);
const char *wx_cond_name(wx_cond_t c); /* "Partly cloudy" */

/* Coordinates in ten-thousandths of a degree (40.7128 -> 407128), as text with 4
 * decimals ("40.7128"), the most MET Norway and the NWS take. */
void wx_coord_text(int32_t v, char *out, int cap);

/* The requests. Each returns false if the address does not fit. */
bool wx_url_metno(int32_t lat, int32_t lon, char *out, int cap);
bool wx_url_nws_points(int32_t lat, int32_t lon, char *out, int cap);
bool wx_url_owm(bool forecast, int32_t lat, int32_t lon, const char *key, char *out, int cap);
bool wx_url_pirate(int32_t lat, int32_t lon, const char *key, char *out, int cap);
/* Alerts: the NWS's for a point; MET Norway's MetAlerts (in English) for a point. */
bool wx_url_nws_alerts(int32_t lat, int32_t lon, char *out, int cap);
bool wx_url_metalerts(int32_t lat, int32_t lon, char *out, int cap);
/* MetAlerts covers Norway (and its seas): asked only there. */
bool wx_in_norway(int32_t lat, int32_t lon);

/* ---- Parsers (each false if the answer is not what the service sends) ---- */

/* MET Norway: now = the entry closest to `now`; days from the hourly and 6-hourly steps. */
bool wx_parse_metno(const char *json, int len, const tz_rule_t *tz, int64_t now, wx_forecast_t *f);
/* NWS /points: the forecast addresses (12-hour and hourly; hourly "" if not given) and
 * the place ("New York, NY"). */
bool wx_parse_nws_points(const char *json, int len, char *forecast_url, char *hourly_url,
                         int url_cap, char *place, int place_cap);
/* NWS forecast: day and night periods; "now" from the first period. */
bool wx_parse_nws_forecast(const char *json, int len, wx_forecast_t *f);
/* NWS hourly forecast: fills f's steps only (and the humidity "now", if missing). */
bool wx_parse_nws_hourly(const char *json, int len, wx_forecast_t *f);
/* Alerts (fill f's alerts only): the NWS's /alerts/active, MET Norway's MetAlerts.
 * `now` drops alerts that have already ended. */
bool wx_parse_nws_alerts(const char *json, int len, int64_t now, wx_forecast_t *f);
bool wx_parse_metalerts(const char *json, int len, int64_t now, wx_forecast_t *f);
/* OpenWeatherMap: /weather fills "now" and the place; /forecast (3-hourly) the days. */
bool wx_parse_owm_weather(const char *json, int len, wx_forecast_t *f);
bool wx_parse_owm_forecast(const char *json, int len, const tz_rule_t *tz, wx_forecast_t *f);
/* Pirate Weather (units=si): now, days, hours and alerts. */
bool wx_parse_pirate(const char *json, int len, const tz_rule_t *tz, wx_forecast_t *f);

/* Puts an alert into f, keeping the WX_ALERTS most severe, most severe first. */
void wx_alert_add(wx_forecast_t *f, const wx_alert_t *a);
/* Alert text from a description and an instruction: single line breaks (the services wrap
 * at ~70 columns) become spaces, blank lines start a paragraph, cut with "..." to fit. */
void wx_alert_text(char *out, int cap, const char *desc, const char *instr);
const char *wx_severity_name(wx_severity_t s); /* "Severe" */

/* Condition codes (tests). */
wx_cond_t wx_cond_metno(const char *symbol); /* "lightrainshowers_day" */
wx_cond_t wx_cond_nws_icon(const char *url); /* ".../icons/land/day/rain_showers,40?size=..." */
wx_cond_t wx_cond_owm(int id);               /* 500 */
wx_cond_t wx_cond_pirate(const char *icon);  /* "partly-cloudy-day" */

/* ---- Showing values ---- */

/* "12" in °C or °F from tenths of °C ("--" for WX_NONE). The fonts have no degree sign:
 * the app draws a small ring after it, as Air does. */
void wx_temp_text(int16_t tenths_c, bool fahrenheit, char *out, int cap);
/* "NW" from degrees. */
const char *wx_compass(int16_t deg);

#endif
