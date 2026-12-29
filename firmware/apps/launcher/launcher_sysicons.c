/*
 * launcher_sysicons.c — the built-in apps' icons in the launcher's title row (os/statusbar.h): an
 * unread count for Mail, Messages and Mesh, a mark while GPS records a track, the Clock's next
 * alarm and its running timer, and a note while music plays or waits paused (Now Playing). Each shows only while it has something to say; the user shows,
 * hides and places them in Quick Buttons like card apps' icons. They ask nobody: they are the
 * system's own.
 */
#include <stdio.h>
#include <string.h>

#include "apps/calls/calls.h"
#include "apps/clock/clock.h"
#include "apps/gps/gps_app.h"
#include "apps/launcher/launcher.h"
#include "apps/mail/mailapp.h"
#include "apps/mesh/mesh.h"
#include "apps/messages/messages.h"
#include "apps/nowplaying/nowplaying.h"
#include "apps/radio/radio_app.h"
#include "hal.h"
#include "os/alarm.h"
#include "os/call.h"
#include "os/cell.h"
#include "os/dt.h"
#include "os/gps.h"
#include "os/media.h"
#include "os/radio.h"
#include "os/mesh.h"
#include "os/statusbar.h"
#include "os/tz.h"
#include "pda.h"

/* 16 x 16, two bytes a row, the top bit leftmost. */
static const uint8_t k_mail[32] = {0x00, 0x00, 0x00, 0x00, 0x7f, 0xfe, 0x60, 0x06, 0x50, 0x0a, 0x48, 0x12, 0x44,
                                   0x22, 0x42, 0x42, 0x41, 0x82, 0x40, 0x02, 0x40, 0x02, 0x7f, 0xfe, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t k_call[32] = {0x00, 0x00, 0x30, 0x00, 0x78, 0x00, 0x7c, 0x00, 0x78, 0x00, 0x30, 0x00, 0x38, 0x00, 0x1c, 0x00, 0x0e, 0x18, 0x07, 0x3c, 0x03, 0xfe, 0x01, 0xfe, 0x00, 0xfc, 0x00, 0x78, 0x00, 0x00, 0x00, 0x00};
static const uint8_t k_text[32] = {0x00, 0x00, 0x3f, 0xfc, 0x40, 0x02, 0x4f, 0xf2, 0x40, 0x02, 0x4f, 0xc2, 0x40,
                                   0x02, 0x3d, 0xfc, 0x05, 0x00, 0x06, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t k_mesh[32] = {0x00, 0x00, 0x20, 0x04, 0x48, 0x12, 0x91, 0x89, 0xa2, 0x45, 0xa2, 0x45, 0x91,
                                   0x89, 0x49, 0x92, 0x21, 0x84, 0x01, 0x80, 0x03, 0xc0, 0x06, 0x60, 0x00, 0x00,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t k_gps[32] = {0x00, 0x00, 0x07, 0xe0, 0x0c, 0x30, 0x18, 0x18, 0x11, 0x88, 0x13, 0xc8, 0x11,
                                  0x88, 0x18, 0x18, 0x0c, 0x30, 0x06, 0x60, 0x03, 0xc0, 0x01, 0x80, 0x00, 0x00,
                                  0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t k_alarm[32] = {0x00, 0x00, 0x60, 0x0c, 0xc7, 0xc6, 0x98, 0x32, 0x21, 0x08, 0x41, 0x04, 0x41,
                                    0x04, 0x41, 0xc4, 0x40, 0x04, 0x40, 0x04, 0x20, 0x08, 0x18, 0x30, 0x27, 0xc8,
                                    0x40, 0x04, 0x00, 0x00, 0x00, 0x00};
static const uint8_t k_timer[32] = {0x00, 0x00, 0x3f, 0xf8, 0x10, 0x10, 0x10, 0x10, 0x0b, 0xa0, 0x05, 0x40, 0x02,
                                    0x80, 0x01, 0x00, 0x02, 0x80, 0x04, 0x40, 0x09, 0x20, 0x13, 0x90, 0x17, 0xd0,
                                    0x3f, 0xf8, 0x00, 0x00, 0x00, 0x00};

static const uint8_t k_music[32] = {0x00, 0x00, 0x03, 0xfc, 0x03, 0xfc, 0x02, 0x04, 0x02, 0x04, 0x02, 0x04, 0x02, 0x04, 0x02, 0x04, 0x02, 0x04, 0x1e, 0x3c, 0x3e, 0x7c, 0x3e, 0x7c, 0x1c, 0x38, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

static int s_mail = -1; /* Mail's unread count, worked out on a full refresh only (it reads the card) */

/* Labels are English: the file keeps them so, and they are translated where shown. */
static void put(const os_app_t *app, int id, const uint8_t *bits, const char *label, const char *text, bool on,
                bool shows)
{
    if (!shows) {
        sb_system(app, id, NULL);
        return;
    }
    pda_title_icon_t t;
    memset(&t, 0, sizeof(t));
    memcpy(t.bits, bits, sizeof(t.bits));
    snprintf(t.label, sizeof(t.label), "%s", label);
    snprintf(t.text, sizeof(t.text), "%s", text ? text : "");
    t.on = on ? 1 : 0;
    sb_system(app, id, &t);
}

static void count_icon(const os_app_t *app, const uint8_t *bits, const char *label, int n)
{
    char t[8];
    snprintf(t, sizeof(t), "%d", n > 999 ? 999 : n < 0 ? 0 : n);
    put(app, 0, bits, label, t, false, n > 0);
}

/* A signature of what shows, to tell the launcher whether to lay its row out again. */
static uint32_t shape(void)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < sb_count(); i++) {
        const sb_item_t *it = sb_get(i);
        h = (h ^ (uint32_t)(sb_live(i) ? 1 + it->icon.on : 0)) * 16777619u;
        for (const char *c = it->icon.text; *c; c++) {
            h = (h ^ (uint8_t)*c) * 16777619u;
        }
    }
    return h;
}

bool launcher_sys_icons(bool full)
{
    uint32_t before = shape();
    if (full || s_mail < 0) {
        pda_unread_t u;
        pda_unread(&u);
        s_mail = u.mail;
    }
    count_icon(&mail_app, k_mail, "Unread mail", s_mail);
    put(&calls_app, 0, k_call, "Call in progress", NULL, true, call_busy()); /* put away: the Call key shows it */
    count_icon(&messages_app, k_text, "Unread texts", cell_unread());
    count_icon(&mesh_app, k_mesh, "Mesh messages", mesh_unread());
    put(&gps_app, 0, k_gps, "Recording a track", NULL, true, gps_recording());
    put(&nowplaying_app, 0, k_music, media_playing() ? "Music playing" : "Music paused", NULL,
        media_playing(), media_has_queue());
    put(&radio_app, 0, radio_title_icon, "Radio playing", NULL, true, radio_playing());

    char t[16];
    int64_t when = alarm_get(ALARM_CLOCK);
    if (when >= 0) {
        dt_t d;
        dt_from_secs(tz_local(when), &d);
        dt_format_time(d.hour, d.min, t, sizeof(t));
        if (strlen(t) > 7) {
            dt_format_time_tight(d.hour, d.min, t, sizeof(t));
        }
    }
    put(&clock_app, 0, k_alarm, "Next alarm", t, false, when >= 0);
    int64_t left = alarm_get(ALARM_TIMER) - (int64_t)hal_rtc_get();
    if (alarm_get(ALARM_TIMER) >= 0 && left > 0) {
        int64_t min = (left + 59) / 60;
        unsigned h = min / 60 > 99 ? 99u : (unsigned)(min / 60), m = (unsigned)(min % 60);
        snprintf(t, sizeof(t), "%u:%02u", h % 100u, m % 60u);
    }
    put(&clock_app, 1, k_timer, "Timer", t, true, alarm_get(ALARM_TIMER) >= 0 && left > 0);
    return shape() != before;
}

void launcher_phone_icons(bool news)
{
    launcher_sys_icons(news);
}
