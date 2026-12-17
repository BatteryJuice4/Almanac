/*
 * pda_summary.c — pda.h revision 20: read-only summaries of the built-in apps' data for
 * card apps (docs/decisions.md 2026-12-08). Each call loads what it needs onto the app
 * heap above a mark and gives the memory back before returning, as Find does: the running
 * app's own blocks (and pda_malloc's, which only grows inside pda_malloc) lie below the
 * mark and are untouched. The callers' lists are their own memory.
 */
#include <stdio.h>
#include <string.h>

#include "apps/address/bday.h"
#include "apps/datebook/dbk_db.h"
#include "apps/datebook/dbk_sub.h"
#include "apps/todo/todo_db.h"
#include "hal.h"
#include "os/cell.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/mail_acct.h"
#include "os/mail_store.h"
#include "os/mesh.h"
#include "os/notify.h"
#include "os/os.h"
#include "os/powerlog.h"
#include "os/priv.h"
#include "os/tz.h"
#include "os/weather.h"
#include "os/wx_city.h"
#include "pda.h"

#define DAY_S 86400

static bool card(void)
{
    return hal_fs_mounted("/sd");
}

static void copy_line(char *out, int cap, const char *s)
{
    int n = 0;
    while (s && s[n] && s[n] != '\n' && s[n] != '\r' && n < cap - 1) {
        n++;
    }
    /* not in the middle of a UTF-8 character */
    if (s && s[n] && s[n] != '\n' && s[n] != '\r') {
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    memcpy(out, s ? s : "", (size_t)n);
    out[n] = '\0';
}

/* ---- Date Book ---- */

int pda_agenda(int64_t from, int days, pda_agenda_item_t *out, int max)
{
    if (!out || max <= 0 || days < 1) {
        return days < 1 || days > 31 ? PDA_E_INVAL : 0;
    }
    if (days > 31) {
        return PDA_E_INVAL;
    }
    if (!card()) {
        return PDA_E_NOENT;
    }
    size_t mark = os_app_heap_mark();
    int n = 0;
    dbk_sub_compile_stale();
    const bday_t *bdays;
    int nb = bday_load(&bdays);
    dbk_sub_load(); /* subscribed calendars' dates, as Date Book shows them */
    if (dbk_db_init() && dbk_db_load() >= 0) {
        int32_t day0 = (int32_t)(from >= 0 ? from / DAY_S : (from - DAY_S + 1) / DAY_S);
        enum { PER_DAY = 64 };
        int16_t idx[PER_DAY], start[PER_DAY];
        for (int d = 0; d < days && n < max; d++) {
            for (int b = bday_on(bdays, nb, day0 + d, 0); b >= 0 && n < max;
                 b = bday_on(bdays, nb, day0 + d, b + 1)) { /* as Date Book shows them */
                if (priv_findable(bdays[b].priv)) {
                    char title[BDAY_NAME + 16];
                    bday_title(&bdays[b], day0 + d, title, sizeof(title));
                    pda_agenda_item_t *a = &out[n++];
                    memset(a, 0, sizeof(*a));
                    a->start = (int64_t)(day0 + d) * DAY_S;
                    a->minutes = -1;
                    copy_line(a->title, sizeof(a->title), title);
                }
            }
            int day_first = n; /* this day's items, sorted by time below */
            uint32_t refs[PER_DAY];
            int ns = dbk_sub_day(day0 + d, refs, PER_DAY);
            for (int j = 0; j < ns && n < max; j++) {
                const dbk_sub_occ_t *o = dbk_sub_get(refs[j]);
                pda_agenda_item_t *a = &out[n++];
                memset(a, 0, sizeof(*a));
                bool untimed = o->start == DBK_UNTIMED;
                a->start = (int64_t)(day0 + d) * DAY_S + (untimed ? 0 : (int64_t)o->start * 60);
                a->minutes = untimed ? -1 : o->end - o->start;
                copy_line(a->title, sizeof(a->title), dbk_sub_summary(refs[j]));
            }
            int k = dbk_db_day(day0 + d, idx, start, PER_DAY);
            for (int j = 0; j < k && n < max; j++) {
                const dbk_event_t *e = dbk_db_get(idx[j]);
                if (!priv_findable(e->flags & DBK_F_PRIVATE)) {
                    continue;
                }
                pda_agenda_item_t *a = &out[n++];
                memset(a, 0, sizeof(*a));
                bool untimed = e->start == DBK_UNTIMED;
                a->start = (int64_t)(day0 + d) * DAY_S + (untimed ? 0 : (int64_t)start[j] * 60);
                a->minutes = untimed ? -1 : (e->end > e->start ? e->end - e->start : 0);
                a->alarm = e->alarm != DBK_NO_ALARM;
                copy_line(a->title, sizeof(a->title), dbk_db_text(idx[j], DBK_T_SUMMARY));
            }
            for (int i = day_first + 1; i < n; i++) { /* untimed (-1 minutes) at midnight first */
                pda_agenda_item_t t = out[i];
                int p = i;
                while (p > day_first && (out[p - 1].start > t.start ||
                                         (out[p - 1].start == t.start && out[p - 1].minutes >= 0 && t.minutes < 0))) {
                    out[p] = out[p - 1];
                    p--;
                }
                out[p] = t;
            }
        }
        dbk_db_close();
    }
    os_app_heap_release(mark);
    return n;
}

/* ---- To Do ---- */

int pda_todos(int64_t by, bool undated, pda_todo_item_t *out, int max)
{
    if (!out || max <= 0) {
        return 0;
    }
    if (!card()) {
        return PDA_E_NOENT;
    }
    int32_t last = (int32_t)(by >= 0 ? by / DAY_S : (by - DAY_S + 1) / DAY_S);
    size_t mark = os_app_heap_mark();
    int n = 0;
    if (todo_db_init() && todo_db_load() >= 0) {
        /* The file is kept by due date (undated last), then priority (todo_db.h): the
         * order wanted, so the first `max` that qualify are the right ones. */
        for (int i = 0; i < todo_db_count() && n < max; i++) {
            const todo_t *t = todo_db_get(i);
            bool dated = t->due != TODO_NO_DUE;
            if (t->done || !priv_findable(t->priv) || (dated && t->due > last) ||
                (!dated && !undated)) {
                continue;
            }
            pda_todo_item_t *o = &out[n++];
            memset(o, 0, sizeof(*o));
            o->due = dated ? (int64_t)t->due * DAY_S : -1;
            o->priority = t->priority;
            copy_line(o->text, sizeof(o->text), t->text);
        }
    }
    os_app_heap_release(mark);
    /* In case the file was in the user's own order: by due date, undated last, then
     * priority (insertion sort: lists here are short). */
    for (int i = 1; i < n; i++) {
        pda_todo_item_t t = out[i];
        int j = i;
        for (; j > 0; j--) {
            const pda_todo_item_t *p = &out[j - 1];
            int64_t a = p->due < 0 ? INT64_MAX : p->due, b = t.due < 0 ? INT64_MAX : t.due;
            if (a < b || (a == b && p->priority <= t.priority)) {
                break;
            }
            out[j] = *p;
        }
        out[j] = t;
    }
    return n;
}

/* ---- Unread ---- */

void pda_unread(pda_unread_t *out)
{
    if (!out) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->texts = (int16_t)cell_unread();
    out->mesh = (int16_t)mesh_unread();
    out->notifications = (int16_t)notify_count();
    if (!card() || mail_acct_count() == 0) {
        return;
    }
    size_t mark = os_app_heap_mark();
    mstore_state_t *st = os_app_alloc(sizeof(*st));
    char *text = os_app_alloc(MSTORE_STATE_TEXT_MAX);
    int total = 0;
    for (int i = 0; st && text && i < mail_acct_count(); i++) {
        const mail_acct_t *a = mail_acct_get(i);
        if (a && mstore_state_load(a->id, st, text, MSTORE_STATE_TEXT_MAX) >= 0) {
            total += st->n_unseen;
        }
    }
    os_app_heap_release(mark);
    out->mail = (int16_t)(total > INT16_MAX ? INT16_MAX : total);
}

/* ---- Weather ---- */

int pda_forecast(pda_forecast_t *out)
{
    if (!out) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    hal_fs_entry_t st;
    if (!card() || hal_fs_stat(WEATHER_CACHE, &st) != 0 || st.size == 0 ||
        st.size > WEATHER_BUF) {
        return 0;
    }
    size_t mark = os_app_heap_mark();
    weather_t *w = os_app_alloc(sizeof(*w));
    char *buf = os_app_alloc(st.size + 1);
    int have = 0;
    int n = w && buf ? fs_read_file(WEATHER_CACHE, buf, (int)st.size + 1) : -1;
    if (n > 0) {
        memset(w, 0, sizeof(*w));
        wx_clear(&w->f);
        if (weather_cache_parse(w, buf, n)) {
            const wx_forecast_t *f = &w->f;
            w->have = true;
            have = 1;
            out->fetched = w->fetched ? tz_local(w->fetched) : 0;
            snprintf(out->place, sizeof(out->place), "%s", w->place.name[0] ? w->place.name : f->place);
            snprintf(out->text, sizeof(out->text), "%s", f->text);
            out->temp = f->time ? f->temp : PDA_WX_NONE;
            out->humidity = f->time ? f->humidity : PDA_WX_NONE;
            out->cond = f->cond;
            out->night = f->night;
            out->fahrenheit = weather_fahrenheit();
            /* from today in the place's calendar */
            tz_rule_t tz;
            weather_place_tz(&w->place, &tz);
            int32_t today = (int32_t)(tz_rule_local(&tz, hal_rtc_get()) / DAY_S);
            for (int i = 0; i < f->ndays && out->ndays < 7; i++) {
                if (f->days[i].day < today) {
                    continue;
                }
                pda_wx_day_t *d = &out->days[out->ndays++];
                d->date = (int64_t)f->days[i].day * DAY_S;
                d->hi = f->days[i].hi;
                d->lo = f->days[i].lo;
                d->pop = f->days[i].pop;
                d->cond = f->days[i].cond;
            }
            int now[WX_ALERTS];
            int k = weather_alerts_now(w, hal_rtc_get(), now);
            out->nalerts = (uint8_t)k;
            if (k > 0) {
                const wx_alert_t *a = &f->alerts[now[0]];
                out->severity = a->severity;
                snprintf(out->alert, sizeof(out->alert), "%s", a->event);
            }
        }
    }
    os_app_heap_release(mark);
    return have;
}

/* ---- Power ---- */

int pda_power_history(pda_power_event_t *out, int max)
{
    if (!out || max <= 0) {
        return 0;
    }
    /* Read in pieces into the caller's list from its end (records are smaller than its
     * entries), then widened in place from the front. */
    _Static_assert(sizeof(powerlog_rec_t) <= sizeof(pda_power_event_t), "record size");
    powerlog_rec_t *raw = (powerlog_rec_t *)(void *)((char *)out + (size_t)max * sizeof(*out)) - max;
    int n = powerlog_read(raw, max);
    if (n < 0) {
        return PDA_E_IO;
    }
    if (n < max) { /* move the n records to the end, where the widening expects them */
        memmove(raw + (max - n), raw, (size_t)n * sizeof(*raw));
        raw += max - n;
    }
    for (int i = 0; i < n; i++) {
        powerlog_rec_t r = raw[i]; /* read before out[i] may cover it */
        pda_power_event_t *e = &out[i];
        memset(e, 0, sizeof(*e));
        e->time = tz_local((int64_t)r.time);
        e->kind = r.kind;
        e->percent = r.percent;
        e->mv = r.mv;
    }
    return n;
}

unsigned pda_power_source(void)
{
    return hal_power_source() & (PDA_POWER_USB | PDA_POWER_PAD | PDA_POWER_CHARGING |
                                 PDA_POWER_FULL | PDA_POWER_FAULT);
}

int pda_home_place(pda_place_t *out)
{
    if (!out) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    int z = tz_device_index();
    int c = z >= 0 ? wx_city_find(tz_zones[z].id) : -1;
    if (c < 0) {
        return 0;
    }
    weather_place_t p;
    weather_place_city(c, &p);
    out->lat = p.lat;
    out->lon = p.lon;
    snprintf(out->city, sizeof(out->city), "%s", p.name);
    snprintf(out->zone, sizeof(out->zone), "%s", p.tz_id);
    return 1;
}
