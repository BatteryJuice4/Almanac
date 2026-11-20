#include "apps/datebook/dbk_db.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/alarm.h"
#include "os/cfg.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/strpool.h"
#include "os/vtext.h"

#define TAG "datebook"

#define LINE_CAP  (DBK_NOTE_MAX + 300) /* DESCRIPTION: + escapes */
#define UID_MAX   200
#define RRULE_MAX 200
#define CAL_MAX   64
#define SCAN_LINE 512
#define SCAN_EX   32

typedef struct {
    uint32_t off, len;
} range_t;

static struct {
    dbk_event_t *ev;
    int n, cap;
    int32_t *ex;
    int ex_n, ex_cap;
    range_t *rg;
    int rg_n, rg_cap;
    range_t *cal;
    int cal_n;
    sp_t pool;
    char *line;
    char *tmp[DBK_T_COUNT];
    bool writable;
    bool had_file;
    bool has_version; /* the calendar's own VERSION line is among the kept lines */
    unsigned seq;
} s;

static const int s_tmp_cap[DBK_T_COUNT] = {UID_MAX, DBK_TEXT_MAX, DBK_NOTE_MAX + 1, RRULE_MAX};

/* ---- Dates ----------------------------------------------------------------------------- */

static int32_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    return (int32_t)((a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q);
}

static int weekday_of(int32_t day)
{
    return (int)(((day % 7) + 7 + 4) % 7); /* 1970-01-01 was a Thursday */
}

static int32_t week_of(int32_t day)
{
    return floor_div((int64_t)day + 3, 7); /* weeks start on Monday (RFC 5545 WKST) */
}

static int utc_offset_min(void)
{
    return (int)cfg_get_int("clock.utc_offset", 0);
}

static int digits(const char *str, int n)
{
    int v = 0;
    for (int i = 0; i < n; i++) {
        if (str[i] < '0' || str[i] > '9') {
            return -1;
        }
        v = v * 10 + (str[i] - '0');
    }
    return v;
}

/* "20261120" or "20261120T090000[Z]". Minutes = DBK_UNTIMED for a date. */
static bool parse_when(const char *v, int32_t *day, int16_t *min)
{
    size_t len = strcspn(v, ",");
    if (len != 8 && len != 15 && !(len == 16 && v[15] == 'Z')) {
        return false;
    }
    int y = digits(v, 4), m = digits(v + 4, 2), d = digits(v + 6, 2);
    if (y < 1970 || m < 1 || m > 12 || d < 1 || d > dt_days_in_month(y, m)) {
        return false;
    }
    *day = dt_days_from_civil(y, m, d);
    *min = DBK_UNTIMED;
    if (len == 8) {
        return true;
    }
    if (v[8] != 'T') {
        return false;
    }
    int hh = digits(v + 9, 2), mm = digits(v + 11, 2);
    if (hh < 0 || hh > 23 || mm < 0 || mm > 59) {
        return false;
    }
    int t = hh * 60 + mm;
    if (len == 16) {
        /* UTC: move to local time with the device's offset. */
        int64_t abs = (int64_t)*day * 1440 + t + utc_offset_min();
        *day = floor_div(abs, 1440);
        t = (int)(abs - (int64_t)*day * 1440);
    }
    *min = (int16_t)t;
    return true;
}

static void fmt_date(char *out, int cap, int32_t day)
{
    int y, m, d;
    dt_civil_from_days(day, &y, &m, &d);
    snprintf(out, (size_t)cap, "%04d%02d%02d", y, m, d);
}

static void fmt_when(char *out, int cap, int32_t day, int min)
{
    /* min may pass midnight (end times). */
    day += min / 1440;
    min %= 1440;
    int y, m, d;
    dt_civil_from_days(day, &y, &m, &d);
    snprintf(out, (size_t)cap, "%04d%02d%02dT%02d%02d00", y, m, d, min / 60, min % 60);
}

/* "P1W", "-PT15M", "P1DT2H", "PT0S" -> minutes (sign kept). False if not a duration. */
static bool parse_duration(const char *v, int32_t *minutes)
{
    int sign = 1;
    if (*v == '+' || *v == '-') {
        sign = *v == '-' ? -1 : 1;
        v++;
    }
    if (*v++ != 'P') {
        return false;
    }
    int32_t total = 0;
    bool time = false, any = false;
    while (*v) {
        if (*v == 'T') {
            time = true;
            v++;
            continue;
        }
        int32_t n = 0;
        if (*v < '0' || *v > '9') {
            return false;
        }
        while (*v >= '0' && *v <= '9') {
            n = n * 10 + (*v++ - '0');
            if (n > 1000000) {
                return false;
            }
        }
        switch (*v++) {
        case 'W': total += n * 7 * 1440; break;
        case 'D': total += n * 1440; break;
        case 'H': if (!time) return false; total += n * 60; break;
        case 'M': if (!time) return false; total += n; break;
        case 'S': if (!time) return false; total += n / 60; break;
        default: return false;
        }
        any = true;
    }
    *minutes = sign * total;
    return any;
}

/* ---- Rules ----------------------------------------------------------------------------- */

static const char *const s_wd_code[7] = {"SU", "MO", "TU", "WE", "TH", "FR", "SA"};

static int wd_from_code(const char *c)
{
    for (int i = 0; i < 7; i++) {
        if (c[0] == s_wd_code[i][0] && c[1] == s_wd_code[i][1]) {
            return i;
        }
    }
    return -1;
}

static int first_bit(unsigned mask)
{
    for (int i = 0; i < 8; i++) {
        if (mask & (1u << i)) {
            return i;
        }
    }
    return 0;
}

/* Day of the month for "nth weekday" in y/m, or 0 if that month has none. */
static int nth_weekday(int y, int m, int wd, int n)
{
    int first = 1 + (wd - dt_weekday(y, m, 1) + 7) % 7;
    int dim = dt_days_in_month(y, m);
    if (n > 0) {
        int d = first + 7 * (n - 1);
        return d <= dim ? d : 0;
    }
    int d = first;
    while (d + 7 <= dim) {
        d += 7;
    }
    return d;
}

bool dbk_starts_on(const dbk_event_t *e, int32_t day)
{
    if (day < e->day || day > e->until) {
        return false;
    }
    int iv = e->interval ? e->interval : 1;
    switch (e->freq) {
    case DBK_DAILY:
        return (day - e->day) % iv == 0;
    case DBK_WEEKLY: {
        unsigned mask = e->wdays ? e->wdays : 1u << weekday_of(e->day);
        return (mask >> weekday_of(day) & 1) && (week_of(day) - week_of(e->day)) % iv == 0;
    }
    case DBK_MONTHLY:
    case DBK_YEARLY: {
        int y0, m0, d0, y, m, d;
        dt_civil_from_days(e->day, &y0, &m0, &d0);
        dt_civil_from_days(day, &y, &m, &d);
        if (e->freq == DBK_YEARLY) {
            return (y - y0) % iv == 0 && m == m0 && d == d0;
        }
        if (((y - y0) * 12 + (m - m0)) % iv != 0) {
            return false;
        }
        if (e->mweek == 0) {
            return d == d0;
        }
        return d == nth_weekday(y, m, first_bit(e->wdays), e->mweek);
    }
    default:
        return day == e->day;
    }
}

int32_t dbk_next_start(const dbk_event_t *e, int32_t from)
{
    if (from < e->day) {
        from = e->day;
    }
    if (from > e->until) {
        return DBK_NO_DAY;
    }
    int iv = e->interval ? e->interval : 1;
    int32_t found = DBK_NO_DAY;
    switch (e->freq) {
    case DBK_DAILY: {
        int32_t k = (from - e->day + iv - 1) / iv;
        found = e->day + k * iv;
        break;
    }
    case DBK_WEEKLY:
        for (int i = 0; i < 7 * iv; i++) {
            if (dbk_starts_on(e, from + i)) {
                found = from + i;
                break;
            }
        }
        break;
    case DBK_MONTHLY: {
        int y0, m0, d0, y, m, d;
        dt_civil_from_days(e->day, &y0, &m0, &d0);
        dt_civil_from_days(from, &y, &m, &d);
        for (int i = 0; i < 1200 && found == DBK_NO_DAY; i++) {
            if (((y - y0) * 12 + (m - m0)) % iv == 0) {
                int dd = e->mweek ? nth_weekday(y, m, first_bit(e->wdays), e->mweek)
                                  : (d0 <= dt_days_in_month(y, m) ? d0 : 0);
                if (dd) {
                    int32_t c = dt_days_from_civil(y, m, dd);
                    if (c >= from) {
                        found = c;
                    }
                }
            }
            if (++m > 12) {
                m = 1;
                y++;
            }
            if (y > 9999) {
                break;
            }
        }
        break;
    }
    case DBK_YEARLY: {
        int y0, m0, d0, y, m, d;
        dt_civil_from_days(e->day, &y0, &m0, &d0);
        dt_civil_from_days(from, &y, &m, &d);
        for (int i = 0; i < 1000 && y <= 9999 && found == DBK_NO_DAY; i++, y++) {
            if ((y - y0) % iv == 0 && d0 <= dt_days_in_month(y, m0)) {
                int32_t c = dt_days_from_civil(y, m0, d0);
                if (c >= from) {
                    found = c;
                }
            }
        }
        break;
    }
    default:
        found = from == e->day ? e->day : DBK_NO_DAY;
        break;
    }
    return (found != DBK_NO_DAY && found <= e->until) ? found : DBK_NO_DAY;
}

static bool excluded(const dbk_event_t *e, const int32_t *ex, int32_t day)
{
    for (int i = 0; ex && i < e->ex_n; i++) {
        if (ex[e->ex_i + i] == day) {
            return true;
        }
    }
    return false;
}

bool dbk_on_day(const dbk_event_t *e, const int32_t *ex, int32_t day)
{
    int span = (e->start == DBK_UNTIMED && e->span > 1) ? e->span : 1;
    for (int k = 0; k < span; k++) {
        if (dbk_starts_on(e, day - k) && !excluded(e, ex, day - k)) {
            return true;
        }
    }
    return false;
}

int64_t dbk_next_alarm(const dbk_event_t *e, const int32_t *ex, int64_t now)
{
    if (e->alarm == DBK_NO_ALARM) {
        return -1;
    }
    int start = e->start == DBK_UNTIMED ? 0 : e->start;
    int64_t lead = (int64_t)e->alarm * 60 - (int64_t)start * 60; /* alarm = day * 86400 - lead */
    int32_t from = floor_div(now + lead, 86400);
    for (int i = 0; i < 400; i++) {
        int32_t d = dbk_next_start(e, from);
        if (d == DBK_NO_DAY) {
            return -1;
        }
        int64_t t = (int64_t)d * 86400 - lead;
        if (t > now && !excluded(e, ex, d)) {
            return t;
        }
        from = d + 1;
    }
    return -1;
}

void dbk_rule_text(const dbk_event_t *e, char *out, int cap)
{
    static const char *const unit[] = {"", "day", "week", "month", "year"};
    static const char *const once[] = {"None", "Daily", "Weekly", "Monthly", "Yearly"};
    if (e->flags & DBK_F_CUSTOM) {
        snprintf(out, (size_t)cap, "Custom");
    } else if (e->freq > DBK_YEARLY) {
        snprintf(out, (size_t)cap, "None");
    } else if (e->interval > 1) {
        snprintf(out, (size_t)cap, "Every %d %ss", e->interval, unit[e->freq]);
    } else {
        snprintf(out, (size_t)cap, "%s", once[e->freq]);
    }
}

/* Parses an RRULE value. False = something we do not handle. */
static bool parse_rule(dbk_event_t *e, const char *rule, int32_t *count)
{
    char buf[RRULE_MAX];
    snprintf(buf, sizeof(buf), "%s", rule);
    int y0, m0, d0;
    dt_civil_from_days(e->day, &y0, &m0, &d0);
    e->freq = DBK_NONE;
    e->interval = 1;
    e->until = DBK_FOREVER;
    e->wdays = 0;
    e->mweek = 0;
    *count = 0;
    const char *byday = NULL;
    int freq = -1;
    for (char *tok = strtok(buf, ";"); tok; tok = strtok(NULL, ";")) {
        char *eq = strchr(tok, '=');
        if (!eq) {
            return false;
        }
        *eq++ = '\0';
        for (char *p = eq; *p; p++) {
            *p = (char)(*p >= 'a' && *p <= 'z' ? *p - 32 : *p);
        }
        if (!strcmp(tok, "FREQ")) {
            static const char *const names[] = {"", "DAILY", "WEEKLY", "MONTHLY", "YEARLY"};
            for (int i = 1; i <= 4; i++) {
                if (!strcmp(eq, names[i])) {
                    freq = i;
                }
            }
            if (freq < 0) {
                return false;
            }
        } else if (!strcmp(tok, "INTERVAL")) {
            int v = atoi(eq);
            if (v < 1 || v > 255) {
                return false;
            }
            e->interval = (uint8_t)v;
        } else if (!strcmp(tok, "UNTIL")) {
            int16_t t;
            if (!parse_when(eq, &e->until, &t)) {
                return false;
            }
        } else if (!strcmp(tok, "COUNT")) {
            *count = atoi(eq);
            if (*count < 1) {
                return false;
            }
        } else if (!strcmp(tok, "BYDAY")) {
            byday = rule + (eq - buf); /* parsed below, once FREQ is known */
        } else if (!strcmp(tok, "BYMONTHDAY")) {
            if (atoi(eq) != d0 || strchr(eq, ',')) {
                return false;
            }
        } else if (!strcmp(tok, "BYMONTH")) {
            if (atoi(eq) != m0 || strchr(eq, ',')) {
                return false;
            }
        } else if (strcmp(tok, "WKST") != 0) {
            return false;
        }
    }
    if (freq < 0) {
        return false;
    }
    e->freq = (uint8_t)freq;
    if (byday) {
        char days[64];
        int n = 0;
        while (byday[n] && byday[n] != ';' && n < (int)sizeof(days) - 1) {
            days[n] = (char)(byday[n] >= 'a' && byday[n] <= 'z' ? byday[n] - 32 : byday[n]);
            n++;
        }
        days[n] = '\0';
        int items = 0;
        for (char *tok = strtok(days, ","); tok; tok = strtok(NULL, ","), items++) {
            int nth = 0;
            char *p = tok;
            if (*p == '+' || *p == '-' || (*p >= '0' && *p <= '9')) {
                nth = (int)strtol(p, &p, 10);
            }
            int wd = wd_from_code(p);
            if (wd < 0 || p[2]) {
                return false;
            }
            if (e->freq == DBK_WEEKLY && nth == 0) {
                e->wdays |= (uint8_t)(1u << wd);
            } else if (e->freq == DBK_MONTHLY && items == 0 &&
                       ((nth >= 1 && nth <= 5) || nth == -1)) {
                e->wdays = (uint8_t)(1u << wd);
                e->mweek = (int8_t)nth;
            } else {
                return false;
            }
        }
        if (e->freq == DBK_MONTHLY && items != 1) {
            return false;
        }
    }
    return true;
}

static void build_rule(const dbk_event_t *e, char *out, int cap)
{
    static const char *const names[] = {"", "DAILY", "WEEKLY", "MONTHLY", "YEARLY"};
    int n = snprintf(out, (size_t)cap, "FREQ=%s", names[e->freq]);
    if (e->interval > 1) {
        n += snprintf(out + n, (size_t)(cap - n), ";INTERVAL=%d", e->interval);
    }
    if (e->freq == DBK_WEEKLY && e->wdays) {
        n += snprintf(out + n, (size_t)(cap - n), ";BYDAY=");
        bool first = true;
        for (int i = 1; i <= 7; i++) { /* Monday first */
            if (e->wdays & (1u << (i % 7))) {
                n += snprintf(out + n, (size_t)(cap - n), "%s%s", first ? "" : ",",
                              s_wd_code[i % 7]);
                first = false;
            }
        }
    } else if (e->freq == DBK_MONTHLY && e->mweek) {
        n += snprintf(out + n, (size_t)(cap - n), ";BYDAY=%d%s", e->mweek,
                      s_wd_code[first_bit(e->wdays)]);
    }
    if (e->until != DBK_FOREVER) {
        char d[20];
        fmt_date(d, sizeof(d), e->until);
        snprintf(out + n, (size_t)(cap - n), ";UNTIL=%s%s", d,
                 e->start == DBK_UNTIMED ? "" : "T235959");
    }
}

/* ---- Parsing --------------------------------------------------------------------------- */

typedef struct parse parse_t;
struct parse {
    vt_reader_t r;
    bool scan; /* alarm scan: no storage, text cut freely */
    char *text[DBK_T_COUNT];
    int text_cap[DBK_T_COUNT];
    int32_t *ex; /* exclusions: array, used count, capacity */
    int *ex_n, ex_cap;
    bool (*keep)(parse_t *p, uint32_t off, uint32_t len, bool calendar);
    bool (*event)(parse_t *p, dbk_event_t *e);
    bool full; /* storage ran out */
    bool broken;
    /* scan results */
    int64_t now, best;
    int same; /* more alarms at `best` */
    char summary[24], when[20];
    char *label;
    int label_cap;
};

static bool add_range(range_t *a, int *n, int cap, uint32_t off, uint32_t len)
{
    if (*n > 0 && a[*n - 1].off + a[*n - 1].len == off) {
        a[*n - 1].len += len; /* next to the last one: grow it */
        return true;
    }
    if (*n >= cap) {
        return false;
    }
    a[*n].off = off;
    a[*n].len = len;
    (*n)++;
    return true;
}

static bool load_keep(parse_t *p, uint32_t off, uint32_t len, bool calendar)
{
    (void)p;
    return calendar ? add_range(s.cal, &s.cal_n, CAL_MAX, off, len)
                    : add_range(s.rg, &s.rg_n, s.rg_cap, off, len);
}

static bool text_prop(parse_t *p, int field, const char *value, dbk_event_t *e,
                      bool *locked)
{
    if (!p->text[field]) {
        return true;
    }
    if (vt_unescape(value, p->text[field], p->text_cap[field]) < 0 && !p->scan) {
        *locked = true; /* too long to edit: shown cut, kept in the file as it is */
        return false;
    }
    (void)e;
    return true;
}

/* Reads one VEVENT (BEGIN line already read). */
static void parse_event(parse_t *p)
{
    vt_reader_t *r = &p->r;
    dbk_event_t e;
    memset(&e, 0, sizeof(e));
    e.day = DBK_NO_DAY;
    e.until = DBK_FOREVER;
    e.start = DBK_UNTIMED;
    e.alarm = DBK_NO_ALARM;
    e.span = 1;
    e.interval = 1;
    e.raw_off = r->start;
    e.ex_i = (uint16_t)*p->ex_n;
    e.x_i = (uint16_t)s.rg_n;
    for (int i = 0; i < DBK_T_COUNT; i++) {
        if (p->text[i]) {
            p->text[i][0] = '\0';
        }
    }
    int ex_start = *p->ex_n, rg_start = s.rg_n;
    int32_t end_day = DBK_NO_DAY, dur = 0;
    int16_t end_min = DBK_UNTIMED;
    bool has_dur = false, locked = false, ended = false;
    int depth = 0; /* inside a nested component */
    uint32_t sub_start = 0;
    bool in_alarm = false, alarm_ok = false;
    int32_t trigger = 0;

    while (vt_next(r)) {
        if (depth > 0) {
            if (!r->truncated && !strcmp(r->name, "BEGIN")) {
                depth++;
            } else if (!r->truncated && !strcmp(r->name, "END")) {
                if (--depth == 0) {
                    if (in_alarm && alarm_ok && e.alarm == DBK_NO_ALARM) {
                        e.alarm = (int16_t)(trigger > 30000 ? 30000 : trigger);
                    } else if (!p->scan && !p->keep(p, sub_start, r->end - sub_start, false)) {
                        p->full = true;
                    }
                    in_alarm = false;
                }
            } else if (in_alarm && !r->truncated && !strcmp(r->name, "TRIGGER")) {
                char rel[16], val[16];
                bool from_start = !vt_param(r->params, "RELATED", rel, sizeof(rel)) ||
                                  !strcmp(rel, "START");
                bool is_dur = !vt_param(r->params, "VALUE", val, sizeof(val)) ||
                              !strcmp(val, "DURATION");
                int32_t mins = 0;
                alarm_ok = from_start && is_dur && parse_duration(r->value, &mins) && mins <= 0;
                trigger = -mins;
            }
            continue;
        }
        if (vt_is_end(r, "VEVENT")) {
            ended = true;
            break;
        }
        if (!r->truncated && !strcmp(r->name, "BEGIN")) {
            depth = 1;
            sub_start = r->start;
            in_alarm = vt_is_begin(r, "VALARM");
            alarm_ok = false;
            continue;
        }
        const char *n = r->name;
        bool used = false;
        if (r->truncated) {
            if (!strcmp(n, "SUMMARY") || !strcmp(n, "DESCRIPTION") || !strcmp(n, "UID")) {
                locked = true;
            }
        } else if (!strcmp(n, "DTSTART")) {
            used = parse_when(r->value, &e.day, &e.start);
        } else if (!strcmp(n, "DTEND")) {
            used = parse_when(r->value, &end_day, &end_min);
        } else if (!strcmp(n, "DURATION")) {
            used = has_dur = parse_duration(r->value, &dur);
        } else if (!strcmp(n, "SUMMARY")) {
            used = text_prop(p, DBK_T_SUMMARY, r->value, &e, &locked);
        } else if (!strcmp(n, "DESCRIPTION")) {
            used = text_prop(p, DBK_T_NOTE, r->value, &e, &locked);
        } else if (!strcmp(n, "UID")) {
            used = text_prop(p, DBK_T_UID, r->value, &e, &locked);
        } else if (!strcmp(n, "RRULE")) {
            used = p->text[DBK_T_RRULE] && strlen(r->value) < RRULE_MAX;
            if (used) {
                snprintf(p->text[DBK_T_RRULE], RRULE_MAX, "%s", r->value);
            }
        } else if (!strcmp(n, "EXDATE")) {
            used = true;
            for (const char *v = r->value; *v;) {
                int32_t d;
                int16_t t;
                if (!parse_when(v, &d, &t)) {
                    used = false;
                    break;
                }
                if (*p->ex_n < p->ex_cap) {
                    p->ex[(*p->ex_n)++] = d;
                } else if (!p->scan) {
                    p->full = true;
                }
                v = strchr(v, ',');
                v = v ? v + 1 : "";
            }
        } else if (!strcmp(n, "DTSTAMP") || !strcmp(n, "LAST-MODIFIED")) {
            used = true; /* rewritten when the event is saved */
        }
        if (!used && !p->scan && !p->keep(p, r->start, r->end - r->start, false)) {
            p->full = true;
        }
    }
    uint32_t raw_end = r->end;
    if (!ended) {
        p->broken = true;
        return;
    }
    if (e.day == DBK_NO_DAY) {
        /* Not an event we can show: keep the whole block as it is. */
        *p->ex_n = ex_start;
        s.rg_n = rg_start;
        if (!p->scan && !p->keep(p, e.raw_off, raw_end - e.raw_off, true)) {
            p->full = true;
        }
        return;
    }
    e.raw_len = raw_end - e.raw_off;
    e.ex_n = (uint16_t)(*p->ex_n - ex_start);
    e.x_n = (uint16_t)(s.rg_n - rg_start);
    if (p->scan) {
        e.ex_i = 0;
    }
    /* End and span. */
    if (e.start == DBK_UNTIMED) {
        int32_t days = has_dur ? dur / 1440 : (end_day != DBK_NO_DAY ? end_day - e.day : 1);
        e.span = (uint16_t)(days < 1 ? 1 : days > 366 ? 366 : days);
    } else {
        int32_t end = e.start;
        if (has_dur && dur > 0) {
            end = e.start + dur;
        } else if (end_day != DBK_NO_DAY && end_min != DBK_UNTIMED) {
            end = (end_day - e.day) * 1440 + end_min;
        }
        e.end = (int16_t)(end < e.start ? e.start : end > 30000 ? 30000 : end);
    }
    /* Repeat rule. */
    const char *rule = p->text[DBK_T_RRULE] ? p->text[DBK_T_RRULE] : "";
    if (*rule) {
        int32_t count;
        if (!parse_rule(&e, rule, &count)) {
            e.freq = DBK_NONE;
            e.until = DBK_FOREVER;
            e.flags |= DBK_F_CUSTOM;
        } else if (count > 0) {
            int32_t d = e.day;
            for (int32_t i = 1; i < count && d != DBK_NO_DAY; i++) {
                d = dbk_next_start(&e, d + 1);
            }
            e.until = d == DBK_NO_DAY ? e.day : d;
        }
    }
    if (locked) {
        e.flags |= DBK_F_LOCKED;
    }
    if (!p->event(p, &e)) {
        p->full = true;
    }
}

static void parse_file(parse_t *p)
{
    vt_reader_t *r = &p->r;
    bool in_cal = false;
    while (!p->full && !p->broken && vt_next(r)) {
        if (!in_cal) {
            if (vt_is_begin(r, "VCALENDAR")) {
                in_cal = true;
            } else {
                p->broken = true; /* not a calendar: do not touch it */
            }
            continue;
        }
        if (vt_is_end(r, "VCALENDAR")) {
            in_cal = false;
        } else if (vt_is_begin(r, "VEVENT")) {
            parse_event(p);
        } else {
            if (!r->truncated && !strcmp(r->name, "VERSION")) {
                s.has_version = true;
            }
            if (!p->scan && !p->keep(p, r->start, r->end - r->start, true)) {
                p->full = true;
            }
        }
    }
    if (in_cal) {
        p->broken = true; /* cut short */
    }
}

/* ---- Database -------------------------------------------------------------------------- */

static bool load_event(parse_t *p, dbk_event_t *e)
{
    if (s.n >= s.cap) {
        return false;
    }
    const char *t[DBK_T_COUNT];
    for (int i = 0; i < DBK_T_COUNT; i++) {
        t[i] = p->text[i];
    }
    e->text = sp_add(&s.pool, t, DBK_T_COUNT);
    if (e->text == SP_NONE) {
        return false;
    }
    s.ev[s.n++] = *e;
    return true;
}

bool dbk_db_init(void)
{
    memset(&s, 0, sizeof(s));
    s.line = os_app_alloc(LINE_CAP);
    for (int i = 0; i < DBK_T_COUNT; i++) {
        s.tmp[i] = os_app_alloc((size_t)s_tmp_cap[i]);
    }
    s.cal = os_app_alloc(CAL_MAX * sizeof(range_t));
    size_t room = os_app_heap_free();
    if (!s.line || !s.tmp[DBK_T_COUNT - 1] || !s.cal || room < 4096) {
        return false;
    }
    room -= 64; /* alignment */
    s.cap = (int)(room / 4 / sizeof(dbk_event_t));
    s.ex_cap = (int)(room / 32 / sizeof(int32_t));
    s.rg_cap = (int)(room / 16 / sizeof(range_t));
    s.ev = os_app_alloc((size_t)s.cap * sizeof(dbk_event_t));
    s.ex = os_app_alloc((size_t)s.ex_cap * sizeof(int32_t));
    s.rg = os_app_alloc((size_t)s.rg_cap * sizeof(range_t));
    s.pool.cap = (uint32_t)os_app_heap_free() - 16;
    s.pool.buf = os_app_alloc(s.pool.cap);
    s.writable = s.pool.buf != NULL;
    return s.pool.buf != NULL;
}

int dbk_db_load(void)
{
    s.n = s.ex_n = s.rg_n = s.cal_n = 0;
    s.pool.len = 0;
    s.has_version = false;
    s.had_file = false;
    s.writable = s.pool.buf != NULL;
    if (!s.writable) {
        return 0;
    }
    parse_t p;
    memset(&p, 0, sizeof(p));
    int rc = vt_open(&p.r, DBK_FILE, s.line, LINE_CAP);
    if (rc == HAL_FS_ENOENT) {
        return 0;
    }
    if (rc < 0) {
        LOG_E(TAG, "cannot read %s (%d); read-only", DBK_FILE, rc);
        s.writable = false;
        return 0;
    }
    s.had_file = true;
    for (int i = 0; i < DBK_T_COUNT; i++) {
        p.text[i] = s.tmp[i];
        p.text_cap[i] = s_tmp_cap[i];
    }
    p.ex = s.ex;
    p.ex_n = &s.ex_n;
    p.ex_cap = s.ex_cap;
    p.keep = load_keep;
    p.event = load_event;
    parse_file(&p);
    vt_close(&p.r);
    if (p.full) {
        LOG_E(TAG, "%s does not fit in memory; %d event(s) shown read-only", DBK_FILE, s.n);
        s.writable = false;
    } else if (p.broken) {
        LOG_E(TAG, "%s is not a valid calendar; %d event(s) shown read-only", DBK_FILE, s.n);
        s.writable = false;
    }
    LOG_I(TAG, "%d events, %u of %u bytes of text", s.n, (unsigned)s.pool.len,
          (unsigned)s.pool.cap);
    return s.n;
}

bool dbk_db_writable(void)
{
    return s.writable;
}

int dbk_db_count(void)
{
    return s.n;
}

dbk_event_t *dbk_db_get(int i)
{
    return (i >= 0 && i < s.n) ? &s.ev[i] : NULL;
}

const char *dbk_db_text(int i, int field)
{
    return (i >= 0 && i < s.n) ? sp_get(&s.pool, s.ev[i].text, field) : "";
}

static bool set_texts(dbk_event_t *e, const char *uid, const char *summary, const char *note,
                      const char *rule)
{
    const char *t[DBK_T_COUNT] = {uid, summary, note, rule};
    uint32_t off = sp_add(&s.pool, t, DBK_T_COUNT);
    if (off == SP_NONE) {
        return false;
    }
    e->text = off;
    e->flags |= DBK_F_DIRTY;
    return true;
}

bool dbk_db_set_text(int i, const char *summary, const char *note)
{
    dbk_event_t *e = dbk_db_get(i);
    if (!e) {
        return false;
    }
    /* Copy first: the old strings live in the pool that sp_add() appends to. */
    char uid[UID_MAX], rule[RRULE_MAX];
    snprintf(uid, sizeof(uid), "%s", sp_get(&s.pool, e->text, DBK_T_UID));
    snprintf(rule, sizeof(rule), "%s", sp_get(&s.pool, e->text, DBK_T_RRULE));
    return set_texts(e, uid, summary, note, rule);
}

int dbk_db_add(const dbk_event_t *proto, const char *summary, const char *note)
{
    if (s.n >= s.cap) {
        return -1;
    }
    dbk_event_t e = *proto;
    e.raw_off = e.raw_len = 0;
    e.ex_i = e.ex_n = e.x_i = e.x_n = 0;
    e.flags = (uint8_t)((e.flags & DBK_F_NEWRULE) | DBK_F_DIRTY);
    char uid[48];
    snprintf(uid, sizeof(uid), "%08lx-%04x@pico-pda", (unsigned long)hal_rtc_get(),
             (unsigned)((s.seq++ * 7919u + (unsigned)s.n) & 0xffffu));
    if (!set_texts(&e, uid, summary, note, "")) {
        return -1;
    }
    e.flags |= DBK_F_NEWRULE;
    s.ev[s.n] = e;
    return s.n++;
}

void dbk_db_remove(int i)
{
    if (i >= 0 && i < s.n) {
        memmove(&s.ev[i], &s.ev[i + 1], (size_t)(s.n - i - 1) * sizeof(s.ev[0]));
        s.n--;
    }
}

bool dbk_db_exclude(int i, int32_t day)
{
    dbk_event_t *e = dbk_db_get(i);
    if (!e || s.ex_n + e->ex_n + 1 > s.ex_cap) {
        return false;
    }
    /* Copy the event's list to the end, then add the date. */
    int at = s.ex_n;
    memmove(&s.ex[at], &s.ex[e->ex_i], (size_t)e->ex_n * sizeof(int32_t));
    s.ex[at + e->ex_n] = day;
    e->ex_i = (uint16_t)at;
    e->ex_n++;
    s.ex_n = at + e->ex_n;
    e->flags |= DBK_F_DIRTY;
    return true;
}

int dbk_db_day(int32_t day, int16_t *out, int cap)
{
    int n = 0;
    for (int i = 0; i < s.n && n < cap; i++) {
        if (!dbk_on_day(&s.ev[i], s.ex, day)) {
            continue;
        }
        /* Insert: untimed first (file order), then by start time. */
        int key = s.ev[i].start;
        int j = n;
        while (j > 0 && s.ev[out[j - 1]].start > key) {
            out[j] = out[j - 1];
            j--;
        }
        out[j] = (int16_t)i;
        n++;
    }
    return n;
}

/* ---- Saving ---------------------------------------------------------------------------- */

static void write_event(fs_writer_t *w, vt_copy_t *c, const dbk_event_t *e)
{
    char a[40], b[40];
    const char *uid = sp_get(&s.pool, e->text, DBK_T_UID);
    vt_put_raw(w, "BEGIN", "VEVENT");
    vt_put_text(w, "UID", uid);
    /* DTSTAMP is in UTC. */
    int64_t now = hal_rtc_get() - (int64_t)utc_offset_min() * 60;
    dt_t t;
    dt_from_secs(now < 0 ? 0 : now, &t);
    snprintf(a, sizeof(a), "%04d%02d%02dT%02d%02d%02dZ", t.year, t.month, t.day, t.hour, t.min,
             t.sec);
    vt_put_raw(w, "DTSTAMP", a);
    if (e->start == DBK_UNTIMED) {
        fmt_date(a, sizeof(a), e->day);
        fmt_date(b, sizeof(b), e->day + (e->span ? e->span : 1));
        vt_put_raw(w, "DTSTART;VALUE=DATE", a);
        vt_put_raw(w, "DTEND;VALUE=DATE", b);
    } else {
        fmt_when(a, sizeof(a), e->day, e->start);
        fmt_when(b, sizeof(b), e->day, e->end);
        vt_put_raw(w, "DTSTART", a);
        vt_put_raw(w, "DTEND", b);
    }
    vt_put_text(w, "SUMMARY", sp_get(&s.pool, e->text, DBK_T_SUMMARY));
    const char *note = sp_get(&s.pool, e->text, DBK_T_NOTE);
    if (*note) {
        vt_put_text(w, "DESCRIPTION", note);
    }
    const char *rule = sp_get(&s.pool, e->text, DBK_T_RRULE);
    if (!(e->flags & DBK_F_NEWRULE) && *rule) {
        vt_put_raw(w, "RRULE", rule);
    } else if (e->freq != DBK_NONE) {
        char r[RRULE_MAX];
        build_rule(e, r, sizeof(r));
        vt_put_raw(w, "RRULE", r);
    }
    if (e->ex_n) {
        vt_out_t o;
        vt_begin(&o, w, e->start == DBK_UNTIMED ? "EXDATE;VALUE=DATE" : "EXDATE");
        for (int i = 0; i < e->ex_n; i++) {
            if (e->start == DBK_UNTIMED) {
                fmt_date(a, sizeof(a), s.ex[e->ex_i + i]);
            } else {
                fmt_when(a, sizeof(a), s.ex[e->ex_i + i], e->start);
            }
            if (i) {
                vt_raw(&o, ",");
            }
            vt_raw(&o, a);
        }
        vt_end(&o);
    }
    for (int i = 0; i < e->x_n; i++) {
        vt_copy(c, w, s.rg[e->x_i + i].off, s.rg[e->x_i + i].len);
    }
    if (e->alarm != DBK_NO_ALARM) {
        vt_put_raw(w, "BEGIN", "VALARM");
        vt_put_raw(w, "ACTION", "DISPLAY");
        vt_put_text(w, "DESCRIPTION", sp_get(&s.pool, e->text, DBK_T_SUMMARY));
        if (e->alarm == 0) {
            snprintf(a, sizeof(a), "PT0S");
        } else if (e->alarm % 1440 == 0) {
            snprintf(a, sizeof(a), "-P%dD", e->alarm / 1440);
        } else {
            snprintf(a, sizeof(a), "-PT%dM", e->alarm);
        }
        vt_put_raw(w, "TRIGGER", a);
        vt_put_raw(w, "END", "VALARM");
    }
    vt_put_raw(w, "END", "VEVENT");
}

int dbk_db_save(void)
{
    if (!s.writable) {
        return HAL_FS_EINVAL;
    }
    fs_mkdirs(FS_DATA_DIR);
    vt_copy_t c = {.fd = -1};
    if (s.had_file && vt_copy_open(&c, DBK_FILE) < 0) {
        return HAL_FS_EIO;
    }
    fs_writer_t w;
    if (fs_writer_open(&w, DBK_FILE) == 0) {
        vt_put_raw(&w, "BEGIN", "VCALENDAR");
        if (!s.has_version) {
            vt_put_raw(&w, "VERSION", "2.0");
            vt_put_raw(&w, "PRODID", "-//Pico PDA//Date Book//EN");
        }
        int ci = 0;
        for (int i = 0; i < s.n; i++) {
            const dbk_event_t *e = &s.ev[i];
            while (e->raw_len && ci < s.cal_n && s.cal[ci].off < e->raw_off) {
                vt_copy(&c, &w, s.cal[ci].off, s.cal[ci].len);
                ci++;
            }
            if (e->raw_len && !(e->flags & DBK_F_DIRTY)) {
                vt_copy(&c, &w, e->raw_off, e->raw_len);
            } else {
                write_event(&w, &c, e);
            }
        }
        for (; ci < s.cal_n; ci++) {
            vt_copy(&c, &w, s.cal[ci].off, s.cal[ci].len);
        }
        vt_put_raw(&w, "END", "VCALENDAR");
    }
    vt_copy_close(&c);
    int rc = fs_writer_commit(&w);
    if (rc == 0) {
        dbk_db_load(); /* fresh offsets, packed pool */
    }
    return rc;
}

/* ---- Alarm scan ------------------------------------------------------------------------ */

static bool scan_event(parse_t *p, dbk_event_t *e)
{
    int64_t t = dbk_next_alarm(e, p->ex, p->now);
    if (t >= 0 && t == p->best) {
        p->same++;
    } else if (t >= 0 && (p->best < 0 || t < p->best)) {
        p->best = t;
        p->same = 0;
        /* "Summary\n10:00 am" (or the date for an untimed event): the alert's text. */
        dt_t when;
        dt_from_secs(t + (int64_t)e->alarm * 60, &when);
        char tm[20];
        if (e->start == DBK_UNTIMED) {
            dt_format_date_wday(when.year, when.month, when.day, tm, sizeof(tm));
        } else {
            dt_format_time(when.hour, when.min, tm, sizeof(tm));
        }
        snprintf(p->summary, sizeof(p->summary), "%s",
                 p->text[DBK_T_SUMMARY][0] ? p->text[DBK_T_SUMMARY] : "Event");
        snprintf(p->when, sizeof(p->when), "%s", tm);
    }
    *p->ex_n = 0; /* exclusions are per event here */
    return true;
}

int64_t dbk_scan_next_alarm(int64_t now, char *label, int cap)
{
    static char line[SCAN_LINE], summary[48], rule[RRULE_MAX];
    static int32_t ex[SCAN_EX];
    static int ex_n;
    static parse_t p;
    memset(&p, 0, sizeof(p));
    label[0] = '\0';
    if (vt_open(&p.r, DBK_FILE, line, sizeof(line)) < 0) {
        return -1;
    }
    p.scan = true;
    p.text[DBK_T_SUMMARY] = summary;
    p.text_cap[DBK_T_SUMMARY] = sizeof(summary);
    p.text[DBK_T_RRULE] = rule;
    p.text_cap[DBK_T_RRULE] = sizeof(rule);
    ex_n = 0;
    p.ex = ex;
    p.ex_n = &ex_n;
    p.ex_cap = SCAN_EX;
    p.event = scan_event;
    p.now = now;
    p.best = -1;
    p.label = label;
    p.label_cap = cap;
    bool keep_version = s.has_version;
    int keep_rg = s.rg_n;
    parse_file(&p);
    s.has_version = keep_version; /* the scan must not disturb a loaded database */
    s.rg_n = keep_rg;
    vt_close(&p.r);
    if (p.best >= 0) {
        char more[8] = "";
        if (p.same) {
            snprintf(more, sizeof(more), " +%d", p.same);
        }
        snprintf(label, (size_t)cap, "%s%s\n%s", p.summary, more, p.when);
    }
    return p.best;
}

static void alarm_fired(void)
{
    dbk_arm_alarm();
}

void dbk_arm_alarm(void)
{
    char label[ALARM_LABEL_MAX];
    int64_t t = dbk_scan_next_alarm(hal_rtc_get(), label, sizeof(label));
    alarm_set(ALARM_DATEBOOK, t, label, t >= 0 ? alarm_fired : NULL);
}
