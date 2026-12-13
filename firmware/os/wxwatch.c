/*
 * wxwatch.c — weather alerts in the background (wxwatch.h). One request at a time, in its
 * own PSRAM area; the alerts already told of are remembered by weather_alert_new()
 * (shared with the Weather app, so an alert is told of once).
 */
#include "os/wxwatch.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/bgwake.h"
#include "os/cfg.h"
#include "os/http.h"
#include "os/net.h"
#include "os/notify.h"
#include "os/sounds.h"
#include "pda.h"
#include "os/os.h"
#include "os/weather.h"
#include "os/wx.h"

#define TAG     "wxwatch"
#define FIRST_S 5 /* the first check, after turning it on */

typedef struct {
    http_t http;
    wx_forecast_t f;
    tz_rule_t tz;
    wx_service_t svc;
    char url[HTTP_HOST_MAX + HTTP_PATH_MAX + 16];
    char buf[];
} watch_t;

static watch_t *s_w;
static int s_cap;
static bool s_busy;

static bool area(void)
{
    if (!s_w) {
        size_t size = 0;
        void *a = hal_wxwatch_area(&size);
        if (size > sizeof(watch_t) + 1024) {
            s_w = a;
            s_cap = (int)(size - sizeof(watch_t));
        }
    }
    return s_w != NULL;
}

bool wxwatch_enabled(void)
{
    return cfg_get_bool("wx.watch", false);
}

void wxwatch_set_enabled(bool on)
{
    if (on == wxwatch_enabled()) {
        return;
    }
    cfg_set_bool("wx.watch", on);
    cfg_save();
    if (!on && s_busy) {
        http_cancel(&s_w->http);
        s_busy = false;
    }
    if (on) {
        bgwake_soon(BG_WEATHER, FIRST_S); /* the first check soon */
    }
}

bool wxwatch_available(void)
{
    wx_service_t s = weather_service();
    return s == WX_SVC_NWS || s == WX_SVC_METNO || s == WX_SVC_PIRATE;
}

bool wxwatch_busy(void)
{
    return s_busy;
}

/* The request for the service and place; false if there is nothing to ask. */
static bool make_url(const weather_place_t *p)
{
    watch_t *w = s_w;
    char key[WEATHER_KEY_MAX + 1];
    w->svc = weather_service();
    switch (w->svc) {
    case WX_SVC_NWS:
        return wx_url_nws_alerts(p->lat, p->lon, w->url, sizeof(w->url));
    case WX_SVC_METNO:
        return wx_in_norway(p->lat, p->lon) &&
               wx_url_metalerts(p->lat, p->lon, w->url, sizeof(w->url));
    case WX_SVC_PIRATE:
        weather_key(WX_SVC_PIRATE, key, sizeof(key));
        return key[0] && wx_url_pirate(p->lat, p->lon, key, w->url, sizeof(w->url));
    default:
        return false;
    }
}

bool wxwatch_check_now(void)
{
    weather_place_t p;
    const os_app_t *cur = os_current_app();
    if (s_busy) {
        return true;
    }
    if (!wxwatch_enabled() || (cur && !strcmp(cur->name, "weather"))) {
        return false; /* the app asks for itself */
    }
    if (!net_enabled() || hal_wifi_state() != HAL_WIFI_CONNECTED) {
        return false;
    }
    if (!area() || !weather_place_default(&p) || !make_url(&p)) {
        return false;
    }
    weather_place_tz(&p, &s_w->tz);
    const char *accept = s_w->svc == WX_SVC_NWS ? "application/geo+json" : "application/json";
    if (!http_get(&s_w->http, s_w->url, accept, NULL, s_w->buf, s_cap)) {
        return false;
    }
    s_busy = true;
    bgwake_ran(BG_WEATHER);
    LOG_I(TAG, "asking for alerts");
    return true;
}

static void finished(void)
{
    watch_t *w = s_w;
    http_t *r = &w->http;
    s_busy = false;
    if (r->err || r->status != 200) {
        LOG_W(TAG, "no answer (%d, status %d)", r->err, r->status);
        bgwake_retry(BG_WEATHER, BGWAKE_RETRY_S);
        return;
    }
    int64_t now = hal_rtc_get();
    wx_clear(&w->f);
    bool ok = w->svc == WX_SVC_NWS     ? wx_parse_nws_alerts(r->body, r->len, now, &w->f)
              : w->svc == WX_SVC_METNO ? wx_parse_metalerts(r->body, r->len, now, &w->f)
                                       : wx_parse_pirate(r->body, r->len, &w->tz, &w->f);
    if (!ok) {
        LOG_W(TAG, "the answer wasn't understood");
        return;
    }
    for (int i = 0; i < w->f.nalerts; i++) {
        const wx_alert_t *a = &w->f.alerts[i];
        if (weather_alert_new(a)) {
            notify_post("weather", a->event, a->area[0] ? a->area : a->text);
            snd_play(PDA_SOUND_MESSAGE);
        }
    }
}

void wxwatch_tick(void)
{
    if (s_busy) {
        http_tick(&s_w->http);
        if (http_done(&s_w->http)) {
            finished();
        }
        return;
    }
    int64_t due = bgwake_due(BG_WEATHER); /* -1 while off: nothing at all */
    if (due >= 0 && hal_rtc_get() >= due && !wxwatch_check_now()) {
        const os_app_t *cur = os_current_app();
        /* not now (no Wi-Fi, Weather open): try again later */
        bgwake_retry(BG_WEATHER,
                     cur && !strcmp(cur->name, "weather") ? WXWATCH_EVERY_S : BGWAKE_RETRY_S);
    }
}

bool wxwatch_handle(const evt_t *e)
{
    if (!s_busy || !http_handle(&s_w->http, e)) {
        return false;
    }
    if (http_done(&s_w->http)) {
        finished();
    }
    return true;
}

int32_t wxwatch_wait_ms(void)
{
    if (s_busy) {
        return http_wait_ms(&s_w->http);
    }
    int64_t due = bgwake_due(BG_WEATHER);
    if (due < 0) {
        return -1;
    }
    int64_t secs = due - hal_rtc_get();
    return secs <= 0 ? 0 : secs > INT32_MAX / 1000 ? INT32_MAX : (int32_t)(secs * 1000);
}
