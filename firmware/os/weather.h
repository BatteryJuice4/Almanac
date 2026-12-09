/*
 * weather.h — getting a forecast (docs/weather.md): the chosen service, its key, the
 * place, the requests, and a copy of the last forecast on the card.
 *
 * The Weather app owns a weather_t (on its app heap, with the buffer the answers go
 * into) and passes it its EVT_NET events and its ticks. One request is open at a time:
 *   MET Norway      one request; a copy fresher than its Expires is used as it is, and an
 *                   older one is checked with If-Modified-Since (the terms of use ask both);
 *                   in Norway, then its alerts (MetAlerts)
 *   NWS             /points (the place's forecast office), its /forecast, its hourly
 *                   forecast, then the alerts for the point; a place outside the US (404) is
 *                   asked of MET Norway instead, with a note
 *   OpenWeatherMap  /weather (now) then /forecast (5 days, 3-hourly), with the user's key
 *   Pirate Weather  one request (days, hours and alerts), with the user's key
 * The hourly forecast and the alerts are extras: if asking for them fails, the forecast
 * is shown without them.
 *
 * Settings: wx.svc (wx_service_t; 0 = not chosen yet: the app asks), wx.key.owm,
 * wx.key.pirate, wx.f (1 °F, 0 °C, missing: °F for the NWS, °C otherwise), wx.city (a
 * built-in city's zone id; "" = the home city, the device's time zone), wx.gps (use the
 * GPS module's position when it has one; default on).
 * The copy: PDA/.cache/weather.json, a cache (safe to delete).
 */
#ifndef PDA_OS_WEATHER_H
#define PDA_OS_WEATHER_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/http.h"
#include "os/tz.h"
#include "os/wx.h"

#define WEATHER_CACHE   "/sd/PDA/.cache/weather.json"
#define WEATHER_BUF     (256 * 1024) /* the largest answer: the NWS's hourly, ~160 KB */
#define WEATHER_KEY_MAX 64
#define WEATHER_STALE_S (3 * 3600) /* a copy older than this is refreshed on opening */

typedef struct {
    char name[WX_PLACE];
    int32_t lat, lon; /* 1e-4 degrees */
    char tz_id[40];   /* the zone its days are counted in ("" = the device's) */
    bool gps;         /* from the GPS module */
} weather_place_t;

typedef enum {
    WEATHER_IDLE,
    WEATHER_BUSY,
    WEATHER_DONE,   /* a new forecast (or the copy confirmed unchanged) */
    WEATHER_FAILED, /* error() says why; the old forecast, if any, stays */
} weather_state_t;

typedef struct {
    /* What is shown */
    bool have; /* f holds a forecast */
    wx_forecast_t f;
    wx_service_t from;     /* the service it came from */
    weather_place_t place; /* where it is for */
    int64_t fetched;       /* when (UTC seconds) */
    char note[64];         /* "Outside the US: forecast from MET Norway", or "" */
    char error[64];
    weather_state_t state;
    /* MET Norway's caching */
    int64_t expires;
    char last_modified[HTTP_DATE_MAX];
    /* The request under way */
    http_t http;
    char *buf;
    int cap, step;
    wx_service_t svc; /* asked of */
    weather_place_t want;
    tz_rule_t tz;
    wx_forecast_t next; /* filled while the answers come */
    char url[HTTP_HOST_MAX + HTTP_PATH_MAX + 16];
    char hourly_url[HTTP_HOST_MAX + HTTP_PATH_MAX + 16]; /* the NWS's, from /points */
    char next_note[64];                                  /* the note once it is done */
} weather_t;

/* Sets up w with a buffer of `cap` bytes (WEATHER_BUF) and loads the card's copy. */
void weather_init(weather_t *w, char *buf, int cap);
/*
 * Gets the forecast for p. `force` (the Refresh button) asks even when MET Norway's copy
 * has not expired. Returns the new state: BUSY (asking), DONE (the copy is still good:
 * nothing asked), or FAILED (w->error: no service, no key, no Wi-Fi...).
 */
weather_state_t weather_refresh(weather_t *w, const weather_place_t *p, bool force);
/* EVT_NET: true if it was this request's (w->state may have changed). */
bool weather_handle(weather_t *w, const evt_t *e);
void weather_tick(weather_t *w);
int32_t weather_wait_ms(const weather_t *w); /* -1 if nothing is under way */
void weather_cancel(weather_t *w);

/* ---- Settings ---- */
wx_service_t weather_service(void); /* WX_SVC_NONE until chosen */
void weather_set_service(wx_service_t s);
void weather_key(wx_service_t s, char *out, int cap); /* "" if none */
void weather_set_key(wx_service_t s, const char *key);
bool weather_fahrenheit(void);
void weather_set_fahrenheit(bool f);
const char *weather_city(void); /* zone id, "" = home */
void weather_set_city(const char *tz_id);
bool weather_use_gps(void);
void weather_set_use_gps(bool on);

/* ---- Places ---- */
/* A built-in city (wx_city.h index). */
void weather_place_city(int city, weather_place_t *p);
/* The default place: wx.city, or the home city; false if neither has coordinates (the
 * device's zone is UTC and no city is chosen). */
bool weather_place_default(weather_place_t *p);
/* A position (from the GPS module), in the device's zone. */
void weather_place_at(double lat, double lon, weather_place_t *p);
/* The time zone the place's days are counted in. */
void weather_place_tz(const weather_place_t *p, tz_rule_t *tz);
/* True the first time an alert is seen (by the app or the background check, os/wxwatch.c),
 * false after: it goes into the notification list once. The last WEATHER_SEEN_MAX are
 * remembered in WEATHER_SEEN_FILE. */
#define WEATHER_SEEN_FILE "/flash/wxalerts.json"
#define WEATHER_SEEN_MAX  16
bool weather_alert_new(const wx_alert_t *a);
/* The alerts of w's forecast still in force at `now` (UTC); out[] gets their indexes. */
int weather_alerts_now(const weather_t *w, int64_t now, int out[WX_ALERTS]);

/* ---- Pure parts (tests) ---- */
/* Writes / reads the copy in the cache's format. */
int weather_cache_text(const weather_t *w, char *out, int cap);
bool weather_cache_parse(weather_t *w, const char *text, int len);

#endif
