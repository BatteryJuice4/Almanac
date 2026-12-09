/*
 * wxwatch.c — weather alerts in the background (wxwatch.h). One request at a time, in its
 * own PSRAM area; the alerts already told of are remembered by weather_alert_new()
 * (shared with the Weather app, so an alert is told of once).
 */
#include "os/wxwatch.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/http.h"
#include "os/net.h"
#include "os/notify.h"
#include "os/os.h"
#include "os/weather.h"
#include "os/wx.h"

#define TAG      "wxwatch"
#define FIRST_MS 5000u              /* after turning on, or at start */
#define RETRY_MS (5u * 60u * 1000u) /* no Wi-Fi, or it failed */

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
static uint64_t s_next; /* hal_time_ms of the next check, 0 = none */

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
    s_next = on ? hal_time_ms() + FIRST_MS : 0;
}

bool wxwatch_available(void)
{
    wx_service_t s = weather_service();
    return s == WX_SVC_NWS || s == WX_SVC_METNO || s == WX_SVC_PIRATE;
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

static void start(void)
{
    weather_place_t p;
    const os_app_t *cur = os_current_app();
    if (cur && !strcmp(cur->name, "weather")) {
        return; /* the app asks for itself */
    }
    if (!net_enabled() || hal_wifi_state() != HAL_WIFI_CONNECTED) {
        s_next = hal_time_ms() + RETRY_MS;
        return;
    }
    if (!area() || !weather_place_default(&p) || !make_url(&p)) {
        return;
    }
    weather_place_tz(&p, &s_w->tz);
    const char *accept = s_w->svc == WX_SVC_NWS ? "application/geo+json" : "application/json";
    if (http_get(&s_w->http, s_w->url, accept, NULL, s_w->buf, s_cap)) {
        s_busy = true;
        LOG_I(TAG, "asking for alerts");
    } else {
        s_next = hal_time_ms() + RETRY_MS;
    }
}

static void finished(void)
{
    watch_t *w = s_w;
    http_t *r = &w->http;
    s_busy = false;
    if (r->err || r->status != 200) {
        LOG_W(TAG, "no answer (%d, status %d)", r->err, r->status);
        s_next = hal_time_ms() + RETRY_MS;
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
    if (!wxwatch_enabled()) {
        s_next = 0;
        return;
    }
    uint64_t now = hal_time_ms();
    if (!s_next) {
        s_next = now + FIRST_MS;
    } else if (now >= s_next) {
        s_next = now + (uint64_t)WXWATCH_EVERY_S * 1000u;
        start();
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
    uint64_t due = s_busy ? 0 : s_next;
    if (s_busy) {
        int32_t h = http_wait_ms(&s_w->http);
        return h;
    }
    if (!due) {
        return -1;
    }
    uint64_t now = hal_time_ms();
    if (due <= now) {
        return 0;
    }
    uint64_t d = due - now;
    return d > INT32_MAX ? INT32_MAX : (int32_t)d;
}
