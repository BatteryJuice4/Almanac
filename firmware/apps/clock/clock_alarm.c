/*
 * clock_alarm.c — the Clock's alarms (clock_alarm.h): the file, the next alarm, the old single
 * alarm moved into the list.
 */
#include "apps/clock/clock_alarm.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/alarm.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/evt.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/tr.h"
#include "os/tz.h"

#define TAG      "clock"
#define LINE_MAX 512 /* an alarm's line: its label and sound, escaped */

static int64_t s_armed = -1; /* the time ALARM_CLOCK was armed for */

/* ---- The pure part --------------------------------------------------------------------- */

void calarm_new(calarm_t *a)
{
    memset(a, 0, sizeof(*a));
    a->minute = 7 * 60;
    a->days = CALARM_EVERY_DAY;
    a->on = true;
}

int64_t calarm_next(const calarm_t *a, int64_t now)
{
    if (!a->on || a->minute < 0 || a->minute >= 1440) {
        return -1;
    }
    /* Local wall time, so 7:00 stays 7:00 across daylight-saving changes. */
    int32_t day = dt_day_of(tz_local(now));
    for (int i = 0; i < 9; i++) {
        int32_t d = day + i;
        int wday = (int)(((d % 7) + 7 + 4) % 7); /* day 0, 1970-01-01, was a Thursday */
        if (a->days && !(a->days & (1u << wday))) {
            continue;
        }
        int64_t t = tz_utc((int64_t)d * 86400 + (int64_t)a->minute * 60);
        if (t > now) {
            return t;
        }
    }
    return -1;
}

void calarm_days_text(uint8_t days, char *out, int cap)
{
    days &= CALARM_EVERY_DAY;
    const char *whole = days == 0                  ? "Once"
                        : days == CALARM_EVERY_DAY ? "Every day"
                        : days == CALARM_WEEKDAYS  ? "Weekdays"
                        : days == CALARM_WEEKENDS  ? "Weekends"
                                                   : NULL;
    if (whole) {
        snprintf(out, (size_t)cap, "%s", tr(whole));
        return;
    }
    int len = 0;
    out[0] = '\0';
    for (int col = 0; col < 7 && len < cap; col++) {
        int wday = dt_col_wday(col);
        if (days & (1u << wday)) {
            len += snprintf(out + len, (size_t)(cap - len), "%s%s", len ? ", " : "",
                            tr(dt_wday_short[wday]));
        }
    }
}

/* ---- The file -------------------------------------------------------------------------- */

/* One alarm from its line ("{...}," ); false for the first and last lines or a bad one. */
static bool parse(const char *line, calarm_t *a)
{
    const char *b = strchr(line, '{'), *e = strrchr(line, '}');
    if (!b || !e || e < b || !strncmp(b, "{\"alarms\"", 9)) {
        return false;
    }
    memset(a, 0, sizeof(*a));
    a->minute = -1;
    json_t j;
    char key[16];
    int32_t v;
    json_init(&j, b, (size_t)(e - b + 1));
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "time") && json_get_int(&j, &v)) {
            a->minute = (int16_t)(v >= 0 && v < 1440 ? v : -1);
        } else if (!strcmp(key, "days") && json_get_int(&j, &v)) {
            a->days = (uint8_t)(v & CALARM_EVERY_DAY);
        } else if (!strcmp(key, "on")) {
            json_get_bool(&j, &a->on);
        } else if (!strcmp(key, "radio")) {
            json_get_bool(&j, &a->radio);
        } else if (!strcmp(key, "label")) {
            json_get_str(&j, a->label, sizeof(a->label));
        } else if (!strcmp(key, "sound")) {
            json_get_str(&j, a->sound, sizeof(a->sound));
        } else {
            json_skip(&j);
        }
    }
    return !j.err && a->minute >= 0;
}

/* Calls fn for each alarm in the file, in order, until it returns false. */
static void each(bool (*fn)(const calarm_t *a, void *ctx), void *ctx)
{
    fs_reader_t rd;
    if (fs_reader_open(&rd, CALARM_FILE) < 0) {
        return;
    }
    char line[LINE_MAX];
    calarm_t a;
    int n = 0;
    while (n < CALARM_MAX && fs_reader_line(&rd, line, sizeof(line)) >= 0) {
        if (parse(line, &a)) {
            n++;
            if (!fn(&a, ctx)) {
                break;
            }
        }
    }
    fs_reader_close(&rd);
}

static void write_one(fs_writer_t *w, const calarm_t *a, bool first)
{
    fs_writer_printf(w, "%s{\"time\":%d,\"on\":%s,\"days\":%d,\"label\":", first ? "" : ",\n",
                     a->minute, a->on ? "true" : "false", a->days & CALARM_EVERY_DAY);
    json_write_str(w, a->label);
    fs_writer_puts(w, ",\"sound\":");
    json_write_str(w, a->sound);
    fs_writer_printf(w, ",\"radio\":%s}", a->radio ? "true" : "false");
}

static bool write_all(const calarm_t *a, int n)
{
    fs_writer_t w;
    if (fs_writer_open(&w, CALARM_FILE) != 0) {
        LOG_W(TAG, "%s could not be written", CALARM_FILE);
        return false;
    }
    fs_writer_puts(&w, "{\"alarms\":[\n");
    for (int i = 0; i < n && i < CALARM_MAX; i++) {
        write_one(&w, &a[i], i == 0);
    }
    fs_writer_puts(&w, "\n]}\n");
    return fs_writer_commit(&w) == 0;
}

typedef struct {
    calarm_t *out;
    int n, cap;
} load_t;

static bool load_one(const calarm_t *a, void *ctx)
{
    load_t *l = ctx;
    l->out[l->n++] = *a;
    return l->n < l->cap;
}

int calarm_load(calarm_t *out, int cap)
{
    load_t l = {out, 0, cap};
    if (cap > 0) {
        each(load_one, &l);
    }
    return l.n;
}

bool calarm_save(const calarm_t *a, int n)
{
    bool ok = write_all(a, n);
    calarm_arm();
    return ok;
}

/* ---- The alarm ------------------------------------------------------------------------- */

typedef struct {
    int64_t now, when;
    calarm_t first; /* the first in the list ringing then */
    int count;
} next_t;

static bool consider(const calarm_t *a, void *ctx)
{
    next_t *b = ctx;
    int64_t t = calarm_next(a, b->now);
    if (t < 0) {
        return true;
    }
    if (b->when < 0 || t < b->when) {
        b->when = t;
        b->first = *a;
        b->count = 1;
    } else if (t == b->when) {
        b->count++;
    }
    return true;
}

/* Once-only alarms that rang at `when` turn off: the file is written again only if one did. */
typedef struct {
    int64_t when;
    bool any;
    fs_writer_t *w;
    int n;
} once_t;

static bool rang_once(const calarm_t *a, int64_t when)
{
    return a->on && !a->days && calarm_next(a, when - 1) == when;
}

static bool find_once(const calarm_t *a, void *ctx)
{
    once_t *o = ctx;
    o->any = rang_once(a, o->when);
    return !o->any;
}

static bool copy_once(const calarm_t *a, void *ctx)
{
    once_t *o = ctx;
    calarm_t c = *a;
    if (rang_once(&c, o->when)) {
        c.on = false;
    }
    write_one(o->w, &c, o->n++ == 0);
    return true;
}

static void turn_off_once(int64_t when)
{
    once_t o = {when, false, NULL, 0};
    each(find_once, &o);
    if (!o.any) {
        return;
    }
    fs_writer_t w;
    if (fs_writer_open(&w, CALARM_FILE) != 0) {
        return;
    }
    o.w = &w;
    fs_writer_puts(&w, "{\"alarms\":[\n");
    each(copy_once, &o);
    fs_writer_puts(&w, "\n]}\n");
    fs_writer_commit(&w);
}

static void fired(void)
{
    if (s_armed >= 0) {
        turn_off_once(s_armed);
    }
    calarm_arm();
    evt_post_simple(EVT_REDRAW); /* the Clock, if open, shows it */
}

void calarm_arm(void)
{
    next_t b;
    memset(&b, 0, sizeof(b));
    b.now = hal_rtc_get();
    b.when = -1;
    each(consider, &b);
    s_armed = b.when;
    if (b.when < 0) {
        alarm_set(ALARM_CLOCK, -1, NULL, NULL);
        return;
    }
    char label[ALARM_LABEL_MAX];
    const char *name = b.first.label[0] ? b.first.label : tr("Alarm");
    if (b.count > 1) {
        snprintf(label, sizeof(label), tr("%s and %d more"), name, b.count - 1);
    } else {
        snprintf(label, sizeof(label), "%s", name);
    }
    alarm_set(ALARM_CLOCK, b.when, label, fired);
    alarm_set_sound(ALARM_CLOCK, b.first.sound[0] ? b.first.sound : calarm_default_sound());
    alarm_set_radio(ALARM_CLOCK, b.first.radio);
}

const char *calarm_default_sound(void)
{
    return cfg_get_str("clock.alarm_sound", "");
}

void calarm_set_default_sound(const char *spec)
{
    cfg_set_str("clock.alarm_sound", spec ? spec : "");
    cfg_save();
    calarm_arm();
}

void calarm_init(void)
{
    /* Before 2026-12-29 the Clock had one daily alarm in settings: it becomes the first. */
    if (!fs_exists(CALARM_FILE) &&
        (cfg_get_int("clock.alarm", -1) >= 0 || cfg_get_bool("clock.alarm_on", false))) {
        calarm_t a;
        calarm_new(&a);
        int32_t m = cfg_get_int("clock.alarm", a.minute);
        a.minute = (int16_t)(m >= 0 && m < 1440 ? m : a.minute);
        a.on = cfg_get_bool("clock.alarm_on", false);
        a.radio = cfg_get_bool("clock.radio", false);
        write_all(&a, 1);
    }
    alarm_set_rearm(ALARM_CLOCK, calarm_arm);
    calarm_arm();
}
