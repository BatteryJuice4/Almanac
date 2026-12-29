/*
 * clock_timer.c — the Clock's timers, stopwatch and focus timer (clock_timer.h).
 *
 * The file, CTIMER_FILE:
 *   {"timers":[{"name":"Tea","secs":180,"end":0,"left":180}, ...],
 *    "focus":{"work":25,"break":5,"phase":0,"end":0,"rounds":0},
 *    "watch":{"on":false,"acc":0,"rtc":0,"laps":[12300, ...]}}
 * Times are UTC seconds, "acc" and laps milliseconds. Unknown keys are skipped.
 */
#include "apps/clock/clock_timer.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/alarm.h"
#include "os/cfg.h"
#include "os/evt.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/tr.h"
#include "os/os.h"

#define TAG      "clock"
#define FILE_MAX (256 * 1024) /* 999 timers with long sound names */

_Static_assert(CTIMER_MAX * sizeof(ctimer_t) <= HAL_SCHED_REMIND_AT, "timers fit hal_sched_area()");

static ctimer_state_t s_st = {.work_min = 25, .break_min = 5};
static int64_t s_armed = -1; /* the time ALARM_TIMER was armed for */

ctimer_state_t *ctimer(void)
{
    return &s_st;
}

/* ---- Formatting ------------------------------------------------------------------------ */

void ctimer_format(int32_t secs, char *out, int cap)
{
    if (secs < 0) {
        secs = 0;
    }
    int h = (int)(secs / 3600), m = (int)(secs / 60 % 60), s = (int)(secs % 60);
    if (h) {
        snprintf(out, (size_t)cap, "%d:%02d:%02d", h, m, s);
    } else {
        snprintf(out, (size_t)cap, "%d:%02d", m, s);
    }
}

void ctimer_format_ms(int64_t ms, char *out, int cap)
{
    if (ms < 0) {
        ms = 0;
    }
    char t[16];
    ctimer_format((int32_t)(ms / 1000), t, sizeof(t));
    snprintf(out, (size_t)cap, "%s.%d", t, (int)(ms / 100 % 10));
}

/* ---- The pure part --------------------------------------------------------------------- */

int32_t ctimer_left(const ctimer_t *t, int64_t now)
{
    if (!t->end) {
        return t->left;
    }
    int64_t d = t->end - now;
    return d < 0 ? 0 : (int32_t)d;
}

int64_t ctimer_next(const ctimer_state_t *s)
{
    int64_t next = -1;
    for (int i = 0; i < s->n; i++) {
        if (s->t[i].end && (next < 0 || s->t[i].end < next)) {
            next = s->t[i].end;
        }
    }
    if (s->phase != FOCUS_OFF && (next < 0 || s->phase_end < next)) {
        next = s->phase_end;
    }
    return next;
}

void ctimer_due_text(const ctimer_state_t *s, int64_t when, char *msg, int cap, const char **sound)
{
    int ended = 0;
    const ctimer_t *first = NULL;
    for (int i = 0; i < s->n; i++) {
        const ctimer_t *t = &s->t[i];
        if (t->end && t->end <= when) {
            if (!ended) {
                first = t;
            }
            ended++;
        }
    }
    if (sound) {
        *sound = first ? first->sound : "";
    }
    const char *focus = NULL;
    char focus_more[40] = "";
    if (s->phase != FOCUS_OFF && s->phase_end <= when) {
        if (s->phase == FOCUS_WORK) {
            focus = tr("Time for a break");
            snprintf(focus_more, sizeof(focus_more), tr("%d min break"), s->break_min);
        } else {
            focus = tr("Back to work");
            snprintf(focus_more, sizeof(focus_more), tr("%d min of work"), s->work_min);
        }
    }
    if (cap <= 0) {
        return;
    }
    msg[0] = '\0';
    if (ended == 1) {
        char len[16];
        ctimer_format(first->secs, len, sizeof(len));
        snprintf(msg, (size_t)cap, tr("%s is done\n%s timer"), first->name[0] ? first->name : tr("Timer"),
                 len);
    } else if (ended > 1) {
        snprintf(msg, (size_t)cap, tr("%s and %d more\nare done"), first->name, ended - 1);
    } else if (focus) {
        snprintf(msg, (size_t)cap, "%s\n%s", focus, focus_more);
    }
    if (ended && focus) { /* both at once: the focus news as well, on the second line */
        char *nl = strchr(msg, '\n');
        if (nl) {
            snprintf(nl + 1, (size_t)(cap - (nl + 1 - msg)), "%s", focus);
        }
    }
}

int ctimer_due(ctimer_state_t *s, int64_t when, char *msg, int cap)
{
    ctimer_due_text(s, when, msg, cap, NULL);
    int ended = 0;
    for (int i = 0; i < s->n; i++) {
        ctimer_t *t = &s->t[i];
        if (t->end && t->end <= when) {
            t->end = 0;
            t->left = t->secs;
            ended++;
        }
    }
    bool focus = s->phase != FOCUS_OFF && s->phase_end <= when;
    if (focus) {
        if (s->phase == FOCUS_WORK) {
            s->rounds++;
            s->phase = FOCUS_BREAK;
            s->phase_end += (int64_t)s->break_min * 60;
        } else {
            s->phase = FOCUS_WORK;
            s->phase_end += (int64_t)s->work_min * 60;
        }
        if (s->phase_end <= when) { /* long overdue (off for hours): start again from now */
            s->phase_end = when + (int64_t)(s->phase == FOCUS_WORK ? s->work_min : s->break_min) * 60;
        }
    }
    return ended + (focus ? 1 : 0);
}

/* ---- Changes --------------------------------------------------------------------------- */

int ctimer_add(const char *name, int32_t secs)
{
    if (s_st.n >= s_st.cap) {
        return -1;
    }
    ctimer_t *t = &s_st.t[s_st.n];
    memset(t, 0, sizeof(*t));
    snprintf(t->name, sizeof(t->name), "%s", name);
    t->secs = secs < 1 ? 1 : secs > CTIMER_LONGEST ? CTIMER_LONGEST : secs;
    t->left = t->secs;
    return s_st.n++;
}

void ctimer_delete(int i)
{
    if (i < 0 || i >= s_st.n) {
        return;
    }
    memmove(&s_st.t[i], &s_st.t[i + 1], (size_t)(s_st.n - i - 1) * sizeof(ctimer_t));
    s_st.n--;
}

void ctimer_start(int i, int64_t now)
{
    if (i >= 0 && i < s_st.n && !s_st.t[i].end) {
        ctimer_t *t = &s_st.t[i];
        if (t->left <= 0) {
            t->left = t->secs;
        }
        t->end = now + t->left;
    }
}

void ctimer_pause(int i, int64_t now)
{
    if (i >= 0 && i < s_st.n && s_st.t[i].end) {
        ctimer_t *t = &s_st.t[i];
        t->left = ctimer_left(t, now);
        t->end = 0;
    }
}

void ctimer_reset(int i)
{
    if (i >= 0 && i < s_st.n) {
        s_st.t[i].end = 0;
        s_st.t[i].left = s_st.t[i].secs;
    }
}

void ctimer_focus_start(int64_t now)
{
    s_st.phase = FOCUS_WORK;
    s_st.phase_end = now + (int64_t)s_st.work_min * 60;
    s_st.rounds = 0;
}

void ctimer_focus_stop(void)
{
    s_st.phase = FOCUS_OFF;
    s_st.phase_end = 0;
}

int32_t ctimer_focus_left(int64_t now)
{
    if (s_st.phase == FOCUS_OFF) {
        return s_st.work_min * 60;
    }
    int64_t d = s_st.phase_end - now;
    return d < 0 ? 0 : (int32_t)d;
}

/* ---- Stopwatch ------------------------------------------------------------------------- */

int64_t ctimer_sw_ms(void)
{
    if (!s_st.sw_on) {
        return s_st.sw_acc_ms;
    }
    return s_st.sw_acc_ms + (int64_t)(hal_time_ms() - s_st.sw_ms0);
}

void ctimer_sw_start(void)
{
    if (!s_st.sw_on) {
        s_st.sw_on = true;
        s_st.sw_ms0 = hal_time_ms();
        s_st.sw_rtc0 = hal_rtc_get();
    }
}

void ctimer_sw_stop(void)
{
    if (s_st.sw_on) {
        s_st.sw_acc_ms = ctimer_sw_ms();
        s_st.sw_on = false;
    }
}

void ctimer_sw_lap(void)
{
    int64_t ms = ctimer_sw_ms();
    if (s_st.sw_nlaps == CTIMER_LAPS) { /* the oldest goes */
        memmove(&s_st.sw_laps[0], &s_st.sw_laps[1], (CTIMER_LAPS - 1) * sizeof(int32_t));
        s_st.sw_nlaps--;
    }
    s_st.sw_laps[s_st.sw_nlaps++] = ms > INT32_MAX ? INT32_MAX : (int32_t)ms;
}

void ctimer_sw_reset(void)
{
    s_st.sw_on = false;
    s_st.sw_acc_ms = 0;
    s_st.sw_nlaps = 0;
}

/* ---- The alarm ------------------------------------------------------------------------- */

static void fired(void)
{
    /* What was due when it rang (not now: more may have ended while the alert showed;
     * they ring next, the alarm being armed in the past). */
    char msg[ALARM_LABEL_MAX];
    int64_t when = s_armed >= 0 ? s_armed : hal_rtc_get();
    ctimer_due(&s_st, when, msg, sizeof(msg));
    ctimer_save();
    ctimer_arm();
    evt_post_simple(EVT_REDRAW); /* the Clock, if open, shows it */
}

void ctimer_arm(void)
{
    int64_t next = ctimer_next(&s_st);
    s_armed = next;
    if (next < 0) {
        alarm_set(ALARM_TIMER, -1, NULL, NULL);
        return;
    }
    /* The alert's text and sound: what ctimer_due will say then. */
    char msg[ALARM_LABEL_MAX];
    const char *sound = "";
    ctimer_due_text(&s_st, next, msg, sizeof(msg), &sound);
    alarm_set(ALARM_TIMER, next, msg, fired);
    alarm_set_sound(ALARM_TIMER, sound[0] ? sound : ctimer_default_sound());
}

const char *ctimer_default_sound(void)
{
    return cfg_get_str("clock.timer_sound", "");
}

void ctimer_set_default_sound(const char *spec)
{
    cfg_set_str("clock.timer_sound", spec ? spec : "");
    cfg_save();
    ctimer_arm();
}

/* ---- The file -------------------------------------------------------------------------- */

void ctimer_save(void)
{
    fs_writer_t w;
    if (fs_writer_open(&w, CTIMER_FILE) != 0) {
        LOG_W(TAG, "%s could not be written", CTIMER_FILE);
        return;
    }
    fs_writer_puts(&w, "{\"timers\":[");
    for (int i = 0; i < s_st.n; i++) {
        const ctimer_t *t = &s_st.t[i];
        fs_writer_puts(&w, i ? ",\n {\"name\":" : "\n {\"name\":");
        json_write_str(&w, t->name);
        fs_writer_printf(&w, ",\"secs\":%ld,\"end\":%lld,\"left\":%ld", (long)t->secs,
                         (long long)t->end, (long)t->left);
        if (t->sound[0]) {
            fs_writer_puts(&w, ",\"sound\":");
            json_write_str(&w, t->sound);
        }
        fs_writer_puts(&w, "}");
    }
    fs_writer_printf(&w,
                     "],\n\"focus\":{\"work\":%d,\"break\":%d,\"phase\":%d,\"end\":%lld,"
                     "\"rounds\":%d},\n",
                     s_st.work_min, s_st.break_min, s_st.phase, (long long)s_st.phase_end,
                     s_st.rounds);
    /* A running stopwatch is kept as its whole seconds by the clock. */
    fs_writer_printf(&w, "\"watch\":{\"on\":%s,\"acc\":%lld,\"rtc\":%lld,\"laps\":[",
                     s_st.sw_on ? "true" : "false", (long long)s_st.sw_acc_ms,
                     (long long)s_st.sw_rtc0);
    for (int i = 0; i < s_st.sw_nlaps; i++) {
        fs_writer_printf(&w, "%s%ld", i ? "," : "", (long)s_st.sw_laps[i]);
    }
    fs_writer_puts(&w, "]}}\n");
    fs_writer_commit(&w);
}

static void load_timers(json_t *j)
{
    char key[16];
    while (json_arr_next(j) && json_obj_begin(j)) {
        ctimer_t t;
        memset(&t, 0, sizeof(t));
        int32_t v;
        while (json_obj_key(j, key, sizeof(key))) {
            if (!strcmp(key, "name")) {
                json_get_str(j, t.name, sizeof(t.name));
            } else if (!strcmp(key, "secs") && json_get_int(j, &v)) {
                t.secs = v;
            } else if (!strcmp(key, "end") && json_get_int(j, &v)) {
                t.end = v;
            } else if (!strcmp(key, "left") && json_get_int(j, &v)) {
                t.left = v;
            } else if (!strcmp(key, "sound")) {
                json_get_str(j, t.sound, sizeof(t.sound));
            } else {
                json_skip(j);
            }
        }
        if (t.secs > 0 && t.secs <= CTIMER_LONGEST && s_st.n < s_st.cap) {
            if (t.left < 0 || t.left > t.secs) {
                t.left = t.secs;
            }
            s_st.t[s_st.n++] = t;
        }
    }
}

static void load_focus(json_t *j)
{
    char key[16];
    int32_t v;
    while (json_obj_key(j, key, sizeof(key))) {
        if (!json_get_int(j, &v)) {
            json_skip(j);
        } else if (!strcmp(key, "work") && v >= 1 && v <= 180) {
            s_st.work_min = (int16_t)v;
        } else if (!strcmp(key, "break") && v >= 1 && v <= 60) {
            s_st.break_min = (int16_t)v;
        } else if (!strcmp(key, "phase") && v >= FOCUS_OFF && v <= FOCUS_BREAK) {
            s_st.phase = (uint8_t)v;
        } else if (!strcmp(key, "end")) {
            s_st.phase_end = v;
        } else if (!strcmp(key, "rounds") && v >= 0) {
            s_st.rounds = (int16_t)v;
        }
    }
    if (s_st.phase != FOCUS_OFF && s_st.phase_end <= 0) {
        s_st.phase = FOCUS_OFF;
    }
}

static void load_watch(json_t *j)
{
    char key[16];
    int32_t v;
    bool on = false;
    int64_t rtc0 = 0;
    while (json_obj_key(j, key, sizeof(key))) {
        if (!strcmp(key, "on")) {
            json_get_bool(j, &on);
        } else if (!strcmp(key, "acc") && json_get_int(j, &v)) {
            s_st.sw_acc_ms = v < 0 ? 0 : v;
        } else if (!strcmp(key, "rtc") && json_get_int(j, &v)) {
            rtc0 = v;
        } else if (!strcmp(key, "laps") && json_arr_begin(j)) {
            while (json_arr_next(j)) {
                if (json_get_int(j, &v) && s_st.sw_nlaps < CTIMER_LAPS) {
                    s_st.sw_laps[s_st.sw_nlaps++] = v;
                }
            }
        } else {
            json_skip(j);
        }
    }
    if (on) { /* it ran on while the OS was off: count those seconds by the clock */
        int64_t now = hal_rtc_get();
        if (rtc0 > 0 && now > rtc0) {
            s_st.sw_acc_ms += (now - rtc0) * 1000;
        }
        s_st.sw_on = true;
        s_st.sw_ms0 = hal_time_ms();
        s_st.sw_rtc0 = now;
    }
}

static void load(void)
{
    size_t size = 0;
    ctimer_t *area = hal_sched_area(&size);
    memset(&s_st, 0, sizeof(s_st));
    s_st.t = area;
    s_st.cap = size >= CTIMER_MAX * sizeof(ctimer_t) ? CTIMER_MAX : 0;
    s_st.work_min = 25;
    s_st.break_min = 5;
    hal_fs_entry_t st;
    size_t cap = hal_fs_stat(CTIMER_FILE, &st) == 0 && st.size < FILE_MAX ? (size_t)st.size + 1 : FILE_MAX;
    size_t mark = os_app_heap_mark();
    char *text = os_app_alloc(cap);
    int len = text ? fs_read_file(CTIMER_FILE, text, (int)cap) : -1;
    if (len > 0) {
        json_t j;
        char key[16];
        json_init(&j, text, (size_t)len);
        if (json_obj_begin(&j)) {
            while (json_obj_key(&j, key, sizeof(key))) {
                if (!strcmp(key, "timers") && json_arr_begin(&j)) {
                    load_timers(&j);
                } else if (!strcmp(key, "focus") && json_obj_begin(&j)) {
                    load_focus(&j);
                } else if (!strcmp(key, "watch") && json_obj_begin(&j)) {
                    load_watch(&j);
                } else {
                    json_skip(&j);
                }
            }
        }
        if (j.err) {
            LOG_W(TAG, "%s is damaged", CTIMER_FILE);
        }
    }
    os_app_heap_release(mark);
}

void ctimer_init(void)
{
    load();
    alarm_set_rearm(ALARM_TIMER, ctimer_arm);
    ctimer_arm();
}
