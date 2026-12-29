#include "apps/datebook/dbk_db.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/seal.h"
#include "os/alarm.h"
#include "os/alertsnd.h"
#include "os/cfg.h"
#include "os/dbindex.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/late.h"
#include "os/os.h"
#include "os/recid.h"
#include "os/strpool.h"
#include "os/tz.h"
#include "os/tr.h"
#include "os/vtext.h"

#define TAG "datebook"

#define LINE_CAP  SEAL_GROW(DBK_NOTE_MAX + 300) /* DESCRIPTION: + escapes, sealed (os/seal.h) */
#define UID_MAX   200
#define RRULE_MAX 256
#define CAL_MAX   64
#define SCAN_LINE 768 /* a sealed SUMMARY fits */
#define SCAN_EX   32
#define SCAN_OV   32
#define WHEN_MAX  128 /* DTEND, EXDATE, RDATE and RECURRENCE-ID values in one event */
#define ZONES_MAX 12
#define TZID_MAX  64
#define Z_FIRST   2 /* zone numbers of the calendar's TZIDs start here */
#define EV_RG     256 /* separate runs of kept lines in one event (more: view only) */
#define COPY_CAP  (8 * 1024) /* unchanged events are copied this much at once */
#define CACHE_N   4   /* events whose texts were read from the file, kept */
#define EDIT_MAX  (64 * 1024) /* changed events' texts until they are saved */
#define CAND_MAX  1024 /* events dbk_db_day() looks at on one date (more: all of them) */
#define IDX_NAME  "datebook"

/* The file read: datebook.ics, or a subscribed calendar (dbk_db_load_file: read-only, no index). */
static const char *s_path = DBK_FILE;
static bool s_foreign;
#define IDX_TAG   DBX_TAG(2, sizeof(dbk_event_t)) /* 2: shut */

typedef struct {
    uint32_t off, len;
} range_t;

typedef struct {
    int32_t idx;
    int32_t day;
} override_t;

/* An event's texts and kept lines, read from the file. */
typedef struct {
    uint32_t off; /* raw_off of the event held, or UINT32_MAX */
    char *text[DBK_T_COUNT];
    range_t rg[EV_RG];
    int rg_n;
    int32_t rid; /* the date it replaces in its series, or DBK_NO_DAY */
    bool shut;   /* sealed, the key not unlocked (os/seal.h) */
} cached_t;

static struct {
    char *copy; /* COPY_CAP bytes, for saving */
    dbk_event_t *ev;
    int n, cap;
    int32_t *ex;
    int ex_n, ex_cap;
    range_t *cal;
    int cal_n;
    dbk_rule_t *rules;
    int rule_n, rule_cap;
    override_t *ov; /* while loading: moved dates to hide (in the by-date list's room) */
    int ov_n, ov_cap;
    sp_t pool; /* summaries */
    sp_t edit; /* changed events' texts (DBK_T_*) */
    char *line;
    char *tmp[DBK_T_COUNT];
    cached_t *cache;
    int cache_next;
    char *rd_line;
    vt_reader_t rd; /* the file, kept open between event reads (dbk_db_close) */
    bool rd_open;
    uint32_t rd_next;
    uint32_t seed[4]; /* IDs of events that have none yet (recid_from_seed, by offset) */
    /* For dbk_db_day(): single-date events sorted by date at the front, the others
     * (repeating, several days, RDATEs) at the back. Rebuilt after a change. */
    int32_t *byday;
    int n_simple, n_other;
    bool day_ok;
    int32_t *cand;          /* dbk_db_day()'s candidates (CAND_MAX) */
    struct parse *rd_parse; /* event_at()'s parser and its dates */
    int32_t *rd_ex;
    bool writable;
    bool had_file;
    unsigned seal_gen; /* the key (seal_generation) private events' summaries are from */
    bool seal_write;   /* writing the file: private events sealed */
    bool has_version; /* the calendar's own VERSION line is among the kept lines */
} s;

static const int s_tmp_cap[DBK_T_COUNT] = {UID_MAX,   DBK_TEXT_MAX, DBK_NOTE_MAX + 1,
                                           RRULE_MAX, PEOPLE_TEXT,      ALERTSND_SPEC};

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

/* "20261120" or "20261120T090000[Z]" (up to a comma). Minutes = DBK_UNTIMED for a date. */
static bool parse_when(const char *v, int32_t *day, int16_t *min, bool *utc)
{
    size_t len = strcspn(v, ",");
    *utc = len == 16 && v[15] == 'Z';
    if (len != 8 && len != 15 && !*utc) {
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
    if (hh < 0 || hh > 23 || mm < 0 || mm > 59 || digits(v + 13, 2) < 0) {
        return false;
    }
    *min = (int16_t)(hh * 60 + mm);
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

static void fmt_utc(char *out, int cap, int64_t utc)
{
    dt_t t;
    dt_from_secs(utc < 0 ? 0 : utc, &t);
    snprintf(out, (size_t)cap, "%04d%02d%02dT%02d%02d%02dZ", t.year, t.month, t.day, t.hour, t.min,
             t.sec);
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
        case 'W':
            total += n * 7 * 1440;
            break;
        case 'D':
            total += n * 1440;
            break;
        case 'H':
            if (!time)
                return false;
            total += n * 60;
            break;
        case 'M':
            if (!time)
                return false;
            total += n;
            break;
        case 'S':
            if (!time)
                return false;
            total += n / 60;
            break;
        default:
            return false;
        }
        any = true;
    }
    *minutes = sign * total;
    return any;
}

/* ---- Zones ----------------------------------------------------------------------------- */

typedef struct {
    char id[TZID_MAX];
    tz_rule_t rule;
    bool known;   /* from a VTIMEZONE or the built-in list; else read as device time */
    bool in_file; /* the calendar has its VTIMEZONE */
    bool write;   /* a VTIMEZONE must be added on save */
} zone_t;

typedef struct {
    zone_t z[ZONES_MAX];
    int n;
} zones_t;

static zones_t s_db_zones, s_scan_zones;
static zones_t *s_zt = &s_db_zones; /* zones the rule functions use */

static zone_t *zone_at(int z)
{
    return (z >= Z_FIRST && z - Z_FIRST < s_zt->n) ? &s_zt->z[z - Z_FIRST] : NULL;
}

/* Zone number for a TZID, added if new; -1 if the table is full or the name too long. */
static int zone_find(const char *id)
{
    if (strlen(id) >= TZID_MAX) {
        return -1;
    }
    for (int i = 0; i < s_zt->n; i++) {
        if (!strcmp(s_zt->z[i].id, id)) {
            return Z_FIRST + i;
        }
    }
    if (s_zt->n >= ZONES_MAX) {
        return -1;
    }
    zone_t *z = &s_zt->z[s_zt->n];
    memset(z, 0, sizeof(*z));
    snprintf(z->id, sizeof(z->id), "%s", id);
    int b = tz_find(id);
    if (b >= 0) {
        z->known = tz_parse_posix(tz_zones[b].posix, &z->rule);
    }
    return Z_FIRST + s_zt->n++;
}

static int64_t zone_to_utc(int z, int64_t t)
{
    if (z == DBK_ZONE_UTC) {
        return t;
    }
    const zone_t *zt = zone_at(z);
    return (zt && zt->known) ? tz_rule_utc(&zt->rule, t) : tz_utc(t);
}

static int64_t utc_to_zone(int z, int64_t u)
{
    if (z == DBK_ZONE_UTC) {
        return u;
    }
    const zone_t *zt = zone_at(z);
    return (zt && zt->known) ? tz_rule_local(&zt->rule, u) : tz_local(u);
}

/* Moves a zone time into another zone (floating = device time). */
static void conv(int src, int dst, int32_t *day, int16_t *min)
{
    if (*min == DBK_UNTIMED || src == dst) {
        return;
    }
    int64_t t = (int64_t)*day * 86400 + (int64_t)*min * 60;
    t = (dst == DBK_ZONE_FLOAT)   ? tz_local(zone_to_utc(src, t))
        : (src == DBK_ZONE_FLOAT) ? utc_to_zone(dst, tz_utc(t))
                                  : utc_to_zone(dst, zone_to_utc(src, t));
    *day = dt_day_of(t);
    *min = (int16_t)((t - (int64_t)*day * 86400) / 60);
}

/* The zone a value is written in: "Z", a TZID parameter, or floating. */
static int value_zone(const char *params, bool utc, bool *bad)
{
    if (utc) {
        return DBK_ZONE_UTC;
    }
    char id[TZID_MAX + 1];
    if (!params || !vt_param(params, "TZID", id, sizeof(id))) {
        return DBK_ZONE_FLOAT;
    }
    int z = zone_find(id);
    if (z < 0) {
        *bad = true; /* cannot keep this zone: the event becomes view-only */
        return DBK_ZONE_FLOAT;
    }
    return z;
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
    if (e->flags & DBK_F_CUSTOM) {
        return day == e->day || (e->rule && dbk_rule_on(e->rule, e->day, e->start, day));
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
    if (e->flags & DBK_F_CUSTOM) {
        if (from == e->day) {
            return e->day;
        }
        if (!e->rule) {
            return DBK_NO_DAY;
        }
        /* A rule that never matches (Feb 30) must not scan to year 9999. */
        int32_t last = from + 366 * 8;
        return dbk_rule_next(e->rule, e->day, e->start, from, last < e->until ? last : e->until);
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

static bool listed(const int32_t *a, int n, int32_t day)
{
    for (int i = 0; i < n; i++) {
        if (a[i] == day) {
            return true;
        }
    }
    return false;
}

static bool excluded(const dbk_event_t *e, const int32_t *ex, int32_t day)
{
    return ex && listed(ex + e->ex_i, e->ex_n + e->hid_n, day);
}

static const int32_t *rdates(const dbk_event_t *e, const int32_t *ex)
{
    return ex ? ex + e->ex_i + e->ex_n + e->hid_n : NULL;
}

/* An occurrence starts on zone day `day` (rule or RDATE, not excluded). */
static bool starts_full(const dbk_event_t *e, const int32_t *ex, int32_t day)
{
    if (excluded(e, ex, day)) {
        return false;
    }
    return dbk_starts_on(e, day) || (ex && e->rd_n && listed(rdates(e, ex), e->rd_n, day));
}

/* First occurrence (rule or RDATE) on or after `from`, exclusions not checked. */
static int32_t next_occ(const dbk_event_t *e, const int32_t *ex, int32_t from)
{
    int32_t d = dbk_next_start(e, from);
    const int32_t *rd = rdates(e, ex);
    for (int i = 0; rd && i < e->rd_n; i++) {
        if (rd[i] >= from && (d == DBK_NO_DAY || rd[i] < d)) {
            d = rd[i];
        }
    }
    return d;
}

bool dbk_occurs(const dbk_event_t *e, const int32_t *ex, int32_t day, int16_t *start, int32_t *occ)
{
    if (e->start == DBK_UNTIMED || e->zone == DBK_ZONE_FLOAT) {
        int span = (e->start == DBK_UNTIMED && e->span > 1) ? e->span : 1;
        for (int k = 0; k < span; k++) {
            if (starts_full(e, ex, day - k)) {
                if (start) {
                    *start = e->start;
                }
                if (occ) {
                    *occ = day - k;
                }
                return true;
            }
        }
        return false;
    }
    /* Zones differ by up to 26 hours: look at the zone's neighbouring days too. */
    static const int8_t order[] = {0, -1, 1, -2, 2};
    for (int i = 0; i < 5; i++) {
        int32_t zd = day + order[i];
        if (!starts_full(e, ex, zd)) {
            continue;
        }
        int64_t t = tz_local(zone_to_utc(e->zone, (int64_t)zd * 86400 + (int64_t)e->start * 60));
        if (dt_day_of(t) == day) {
            if (start) {
                *start = (int16_t)((t - (int64_t)day * 86400) / 60);
            }
            if (occ) {
                *occ = zd;
            }
            return true;
        }
    }
    return false;
}

bool dbk_on_day(const dbk_event_t *e, const int32_t *ex, int32_t day)
{
    return dbk_occurs(e, ex, day, NULL, NULL);
}

int64_t dbk_next_alarm(const dbk_event_t *e, const int32_t *ex, int64_t now)
{
    if (e->alarm == DBK_NO_ALARM) {
        return -1;
    }
    bool untimed = e->start == DBK_UNTIMED;
    int start = untimed ? 0 : e->start;
    int z = untimed ? DBK_ZONE_FLOAT : e->zone;
    int64_t lead = (int64_t)e->alarm * 60;
    int32_t from =
        dt_day_of(z == DBK_ZONE_FLOAT ? tz_local(now + lead) : utc_to_zone(z, now + lead)) - 1;
    for (int i = 0; i < 400; i++) {
        int32_t d = next_occ(e, ex, from);
        if (d == DBK_NO_DAY) {
            return -1;
        }
        if (!excluded(e, ex, d)) {
            int64_t local = (int64_t)d * 86400 + (int64_t)start * 60;
            int64_t t = (z == DBK_ZONE_FLOAT ? tz_utc(local) : zone_to_utc(z, local)) - lead;
            if (t > now) {
                return t;
            }
        }
        from = d + 1;
    }
    return -1;
}

void dbk_rule_text(const dbk_event_t *e, char *out, int cap)
{
    static const char *const every[] = {"", "Every %d days", "Every %d weeks", "Every %d months",
                                        "Every %d years"};
    static const char *const once[] = {"None", "Daily", "Weekly", "Monthly", "Yearly"};
    if (e->flags & DBK_F_CUSTOM) {
        if (e->rule) {
            dbk_rule_describe(e->rule, out, cap);
        } else {
            snprintf(out, (size_t)cap, "%s", tr("Custom"));
        }
    } else if (e->freq > DBK_YEARLY) {
        snprintf(out, (size_t)cap, "%s", tr("None"));
    } else if (e->interval > 1) {
        snprintf(out, (size_t)cap, tr(every[e->freq]), e->interval);
    } else {
        snprintf(out, (size_t)cap, "%s", tr(once[e->freq]));
    }
}

/* UNTIL in the event's zone, as the last day a repeat may start. */
static bool apply_until(dbk_event_t *e, const char *v)
{
    int32_t d;
    int16_t m;
    bool utc;
    if (!parse_when(v, &d, &m, &utc)) {
        return false;
    }
    if (e->start != DBK_UNTIMED && m != DBK_UNTIMED) {
        conv(utc ? DBK_ZONE_UTC : e->zone, e->zone, &d, &m);
        if (m < e->start) {
            d--; /* that day's start is after UNTIL */
        }
    }
    e->until = d;
    return true;
}

/* Parses an RRULE value into the form's fields. False = a rule the form cannot edit. */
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
            if (!apply_until(e, eq)) {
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
        } else if (strcmp(tok, "WKST") != 0 || strcmp(eq, "MO") != 0) {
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
        char d[48];
        if (e->start == DBK_UNTIMED) {
            fmt_date(d, sizeof(d), e->until);
        } else if (e->zone == DBK_ZONE_FLOAT) {
            fmt_date(d, sizeof(d), e->until);
            snprintf(d + 8, sizeof(d) - 8, "T235959");
        } else {
            /* With a zone, UNTIL must be UTC (RFC 5545 3.3.10). */
            fmt_utc(d, sizeof(d), zone_to_utc(e->zone, (int64_t)e->until * 86400 + 86399));
        }
        snprintf(out + n, (size_t)(cap - n), ";UNTIL=%s", d);
    }
}

/* ---- Parsing --------------------------------------------------------------------------- */

enum { W_END, W_EX, W_RD, W_RID };

typedef struct {
    int32_t day;
    int16_t min;
    uint8_t zone, kind;
} when_t;

static when_t s_when[WHEN_MAX]; /* one event's dates until its zone is known */

typedef struct parse parse_t;
struct parse {
    vt_reader_t r;
    bool scan;       /* no storage, text cut freely */
    bool zones_pass; /* read VTIMEZONEs (a first pass also notes moved dates) */
    bool events_seen, late_zone; /* a VTIMEZONE after an event: that one needs a first pass */
    char *text[DBK_T_COUNT];
    int text_cap[DBK_T_COUNT];
    int32_t *ex; /* event dates: array, used count, capacity */
    int *ex_n, ex_cap;
    bool (*keep)(parse_t *p, uint32_t off, uint32_t len, bool calendar);
    bool (*event)(parse_t *p, dbk_event_t *e);
    range_t *rg; /* the event's kept lines (NULL: only counted) */
    int rg_n;
    uint32_t rg_end; /* end of the last run (runs that touch are one) */
    bool rg_over;    /* more than EV_RG runs */
    bool shut;       /* a value was sealed and could not be opened (os/seal.h) */
    bool full; /* storage ran out */
    bool broken;
    int32_t rid;     /* RECURRENCE-ID of the event just read, or DBK_NO_DAY */
    dbk_rule_t rule; /* the event's custom rule, until event() stores it */
    /* scan results */
    int64_t now, best;
    int same; /* more alarms at `best` */
    char summary[24], when[20];
    uint32_t best_off, best_len; /* the first event at `best`, in the file (its sound) */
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
    if (calendar) {
        return add_range(s.cal, &s.cal_n, CAL_MAX, off, len);
    }
    if (p->rg_n == 0 || off != p->rg_end) {
        if (p->rg_n == EV_RG) {
            p->rg_over = true; /* the event becomes view only */
            return true;
        }
        if (p->rg) {
            p->rg[p->rg_n] = (range_t){off, 0};
        }
        p->rg_n++;
    }
    if (p->rg) {
        p->rg[p->rg_n - 1].len += len;
    }
    p->rg_end = off + len;
    return true;
}

static bool text_prop(parse_t *p, int field, const char *value, bool *locked)
{
    if (!p->text[field]) {
        return true;
    }
    if (vt_unescape(value, p->text[field], p->text_cap[field]) < 0 && !p->scan) {
        *locked = true; /* too long to edit: shown cut, kept in the file as it is */
        return false;
    }
    return true;
}

/* A CONTACT line as a person. False: one to be kept as it is (more than the list holds, a
 * long name, parameters of another program that would be lost). */
static bool contact_prop(const vt_reader_t *r, char *people)
{
    char uid[RECID_MAX + 1] = "", name[PERSON_NAME + 1];
    bool ours = vt_param(r->params, "X-ALMANAC-UID", uid, sizeof(uid));
    return (ours || !r->params[0]) && strlen(uid) < RECID_MAX &&
           people_count(people) < PEOPLE_MAX && vt_unescape(r->value, name, sizeof(name)) >= 0 &&
           strlen(name) < PERSON_NAME && people_add(people, PEOPLE_TEXT, uid, name);
}

/* "+0530", "-0800", "+053000" -> minutes east. */
static bool parse_utc_offset(const char *v, int *min)
{
    size_t len = strlen(v);
    if ((len != 5 && len != 7) || (v[0] != '+' && v[0] != '-')) {
        return false;
    }
    int h = digits(v + 1, 2), m = digits(v + 3, 2);
    if (h < 0 || m < 0 || h > 23 || m > 59) {
        return false;
    }
    *min = (v[0] == '-' ? -1 : 1) * (h * 60 + m);
    return true;
}

typedef struct {
    bool used, has_rule, ended;
    int32_t key; /* DTSTART as YYYYMMDD (Outlook writes 1601), 0 = none */
    int8_t month;
    int16_t min;
    int to;
    tz_change_t ch;
} tzsub_t;

/* A STANDARD/DAYLIGHT RRULE as a yearly change; false if it is not one we can follow. */
static bool sub_rule(const char *v, tzsub_t *sub, int32_t today)
{
    dbk_rule_t rr;
    char until[40];
    if (!dbk_rule_parse(v, &rr, until, sizeof(until)) || rr.freq != DBK_R_YEARLY ||
        rr.interval != 1 || rr.n_yd || rr.n_wn || rr.n_sp) {
        return false;
    }
    tz_change_t c = {0};
    for (int m = 1; m <= 12; m++) {
        if (rr.bymonth >> m & 1) {
            if (c.month) {
                return false; /* one month only */
            }
            c.month = (int8_t)m;
        }
    }
    if (rr.n_nth == 1 && !rr.wdays && !rr.mday_pos && !rr.mday_neg) {
        int n = rr.nth[0].n;
        c.week = (int8_t)(n > 0 ? (n > 4 ? 5 : n) : (n == -1 ? 5 : 4));
        c.wday = (int8_t)rr.nth[0].wd;
    } else if (!rr.n_nth && rr.wdays && !(rr.wdays & (rr.wdays - 1)) && rr.mday_pos) {
        /* BYMONTHDAY=8,9,...,14;BYDAY=SU: the first Sunday on or after the 8th. */
        for (int d = 1; d <= 31; d++) {
            if (rr.mday_pos >> d & 1) {
                c.after = (int8_t)d;
                break;
            }
        }
        c.wday = (int8_t)first_bit(rr.wdays);
        c.week = 1;
    } else {
        return false;
    }
    sub->ch = c;
    if (until[0]) {
        int32_t ud;
        int16_t um;
        bool uu;
        if (parse_when(until, &ud, &um, &uu) && ud < today) {
            sub->ended = true; /* an old rule, no longer used */
        }
    }
    return true;
}

/* Reads a VTIMEZONE (BEGIN line already read) into the zone table. */
static void parse_vtimezone(parse_t *p)
{
    vt_reader_t *r = &p->r;
    char id[TZID_MAX + 1] = "";
    tzsub_t best[2], cur;
    memset(best, 0, sizeof(best));
    memset(&cur, 0, sizeof(cur));
    int kind = -1, depth = 0;
    int32_t today = dt_day_of(hal_rtc_get());
    char rrule[RRULE_MAX] = "";
    while (vt_next(r)) {
        if (!p->scan && !p->keep(p, r->start, r->end - r->start, true)) {
            p->full = true;
        }
        if (r->truncated) {
            continue;
        }
        if (!strcmp(r->name, "BEGIN")) {
            if (kind < 0 && depth == 0 &&
                (vt_is_begin(r, "STANDARD") || vt_is_begin(r, "DAYLIGHT"))) {
                kind = vt_is_begin(r, "DAYLIGHT") ? 1 : 0;
                memset(&cur, 0, sizeof(cur));
                cur.used = true;
                rrule[0] = '\0';
            } else {
                depth++;
            }
            continue;
        }
        if (!strcmp(r->name, "END")) {
            if (depth > 0) {
                depth--;
            } else if (kind >= 0) {
                if (cur.key) {
                    cur.has_rule = rrule[0] && sub_rule(rrule, &cur, today);
                    if (cur.has_rule) {
                        if (!cur.ch.month) {
                            cur.ch.month = cur.month;
                        }
                        cur.ch.minute = cur.min;
                    }
                    tzsub_t *b = &best[kind];
                    bool cur_live = cur.has_rule && !cur.ended;
                    bool b_live = b->has_rule && !b->ended;
                    if (!b->used || (cur_live && !b_live) ||
                        (cur_live == b_live && cur.key >= b->key)) {
                        *b = cur;
                    }
                }
                kind = -1;
            } else {
                break; /* END:VTIMEZONE */
            }
            continue;
        }
        if (depth) {
            continue;
        }
        if (kind < 0) {
            if (!strcmp(r->name, "TZID")) {
                snprintf(id, sizeof(id), "%s", r->value);
            }
            continue;
        }
        if (!strcmp(r->name, "DTSTART")) {
            const char *v = r->value;
            int y = digits(v, 4), m = digits(v + 4, 2), d = digits(v + 6, 2);
            if (y > 0 && m >= 1 && m <= 12 && d >= 1 && d <= 31) {
                cur.key = y * 10000 + m * 100 + d;
                cur.month = (int8_t)m;
                cur.min = 0;
                if (v[8] == 'T' && digits(v + 9, 4) >= 0) {
                    cur.min = (int16_t)(digits(v + 9, 2) * 60 + digits(v + 11, 2));
                }
            }
        } else if (!strcmp(r->name, "TZOFFSETTO")) {
            parse_utc_offset(r->value, &cur.to);
        } else if (!strcmp(r->name, "RRULE") && strlen(r->value) < sizeof(rrule)) {
            snprintf(rrule, sizeof(rrule), "%s", r->value);
        }
    }
    const tzsub_t *st = &best[0], *dl = &best[1];
    if (!id[0]) {
        return;
    }
    int z = zone_find(id);
    zone_t *zt = zone_at(z);
    if (!zt) {
        return;
    }
    zt->in_file = true; /* even if empty: never add a second one */
    if (!st->used && !dl->used) {
        return;
    }
    tz_rule_t tr;
    memset(&tr, 0, sizeof(tr));
    bool st_live = st->used && st->has_rule && !st->ended;
    bool dl_live = dl->used && dl->has_rule && !dl->ended;
    if (st_live && dl_live) {
        tr.has_dst = true;
        tr.std = (int16_t)st->to;
        tr.dst = (int16_t)dl->to;
        tr.to_dst = dl->ch;
        tr.to_std = st->ch;
    } else {
        /* A fixed offset: the rule still in use, else the latest one. */
        const tzsub_t *pick = st_live     ? st
                              : dl_live   ? dl
                              : !dl->used ? st
                              : !st->used ? dl
                                          : (dl->key > st->key ? dl : st);
        tr.std = tr.dst = (int16_t)pick->to;
    }
    zt->rule = tr;
    zt->known = true;
}

static bool add_when(parse_t *p, int *nw, int kind, const char *params, const char *v, bool *bad)
{
    int32_t d;
    int16_t m;
    bool utc;
    if (!parse_when(v, &d, &m, &utc)) {
        return false;
    }
    int z = m == DBK_UNTIMED ? DBK_ZONE_FLOAT : value_zone(params, utc, bad);
    if (*nw >= WHEN_MAX) {
        if (!p->scan) {
            p->full = true;
        }
        return true;
    }
    s_when[(*nw)++] = (when_t){d, m, (uint8_t)z, (uint8_t)kind};
    return true;
}

static bool add_when_list(parse_t *p, int *nw, int kind, const char *params, const char *v,
                          bool *bad)
{
    char type[16];
    if (vt_param(params, "VALUE", type, sizeof(type)) && !strcmp(type, "PERIOD")) {
        return false; /* RDATE periods: kept, not shown */
    }
    while (*v) {
        if (!add_when(p, nw, kind, params, v, bad)) {
            return false;
        }
        v = strchr(v, ',');
        v = v ? v + 1 : "";
    }
    return true;
}

static uint8_t map_freq(int f)
{
    switch (f) {
    case DBK_R_YEARLY:
        return DBK_YEARLY;
    case DBK_R_MONTHLY:
        return DBK_MONTHLY;
    case DBK_R_WEEKLY:
        return DBK_WEEKLY;
    default:
        return DBK_DAILY;
    }
}

/* COUNT: the last start date, found by counting from DTSTART. */
static void apply_count(dbk_event_t *e, int32_t count)
{
    if (count > 3000) {
        return; /* runs for years: treat as open-ended */
    }
    int32_t d = e->day, last = e->day;
    for (int32_t i = 1; i < count; i++) {
        d = dbk_next_start(e, d + 1);
        if (d == DBK_NO_DAY) {
            break;
        }
        last = d;
    }
    e->until = last;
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
    e.begin_len = (uint16_t)(r->end - r->start);
    if (!vt_line_crlf(r)) {
        e.flags |= DBK_F_LF;
    }
    e.ex_i = (uint32_t)*p->ex_n;
    p->rg_n = 0;
    p->rg_over = false;
    p->rid = DBK_NO_DAY;
    for (int i = 0; i < DBK_T_COUNT; i++) {
        if (p->text[i]) {
            p->text[i][0] = '\0';
        }
    }
    int ex_start = *p->ex_n;
    int32_t dur = 0;
    int nw = 0, zone = DBK_ZONE_FLOAT;
    bool has_dur = false, locked = false, ended = false, bad_zone = false, priv = false;
    bool had_uid = false, shut = false;
    int depth = 0; /* inside a nested component */
    uint32_t sub_start = 0;
    bool in_alarm = false, alarm_ok = false;
    int32_t trigger = 0;
    char alarm_sound[ALERTSND_SPEC]; /* the VALARM's X-ALMANAC-SOUND, until it is taken */
    alarm_sound[0] = '\0';

    while (vt_next(r)) {
        if (depth > 0) {
            if (!r->truncated && !strcmp(r->name, "BEGIN")) {
                depth++;
            } else if (!r->truncated && !strcmp(r->name, "END")) {
                if (--depth == 0) {
                    if (in_alarm && alarm_ok && e.alarm == DBK_NO_ALARM) {
                        e.alarm = (int16_t)(trigger > 30000 ? 30000 : trigger);
                        if (p->text[DBK_T_SOUND]) {
                            snprintf(p->text[DBK_T_SOUND], (size_t)p->text_cap[DBK_T_SOUND], "%s",
                                     alarm_sound);
                        }
                    } else if (!p->scan && !p->keep(p, sub_start, r->end - sub_start, false)) {
                        p->full = true;
                    }
                    in_alarm = false;
                }
            } else if (in_alarm && !r->truncated && !strcmp(r->name, "TRIGGER")) {
                char rel[16], val[16];
                bool from_start =
                    !vt_param(r->params, "RELATED", rel, sizeof(rel)) || !strcmp(rel, "START");
                bool is_dur =
                    !vt_param(r->params, "VALUE", val, sizeof(val)) || !strcmp(val, "DURATION");
                int32_t mins = 0;
                alarm_ok = from_start && is_dur && parse_duration(r->value, &mins) && mins <= 0;
                trigger = -mins;
            } else if (in_alarm && !r->truncated && !r->sealed &&
                       !strcmp(r->name, "X-ALMANAC-SOUND") &&
                       vt_unescape(r->value, alarm_sound, (int)sizeof(alarm_sound)) < 0) {
                alarm_sound[0] = '\0'; /* too long to be a sound's name */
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
            alarm_sound[0] = '\0';
            continue;
        }
        const char *n = r->name;
        bool used = false;
        if (r->sealed) {
            shut = true; /* read "": the key is not unlocked */
        }
        if (r->truncated) {
            if (!strcmp(n, "SUMMARY") || !strcmp(n, "DESCRIPTION") || !strcmp(n, "UID")) {
                locked = true;
            }
        } else if (!strcmp(n, "DTSTART")) {
            bool utc;
            used = parse_when(r->value, &e.day, &e.start, &utc);
            if (used) {
                zone =
                    e.start == DBK_UNTIMED ? DBK_ZONE_FLOAT : value_zone(r->params, utc, &bad_zone);
            }
        } else if (!strcmp(n, "DTEND")) {
            used = add_when(p, &nw, W_END, r->params, r->value, &bad_zone);
        } else if (!strcmp(n, "DURATION")) {
            used = has_dur = parse_duration(r->value, &dur);
        } else if (!strcmp(n, "SUMMARY")) {
            used = text_prop(p, DBK_T_SUMMARY, r->value, &locked);
        } else if (!strcmp(n, "DESCRIPTION")) {
            used = text_prop(p, DBK_T_NOTE, r->value, &locked);
        } else if (!strcmp(n, "UID")) {
            had_uid = true;
            used = text_prop(p, DBK_T_UID, r->value, &locked);
        } else if (!strcmp(n, "CONTACT")) {
            used = p->text[DBK_T_PEOPLE] && contact_prop(r, p->text[DBK_T_PEOPLE]);
        } else if (!strcmp(n, "RRULE")) {
            used = p->text[DBK_T_RRULE] && strlen(r->value) < RRULE_MAX;
            if (used) {
                snprintf(p->text[DBK_T_RRULE], RRULE_MAX, "%s", r->value);
            }
        } else if (!strcmp(n, "EXDATE")) {
            used = add_when_list(p, &nw, W_EX, r->params, r->value, &bad_zone);
        } else if (!strcmp(n, "RDATE")) {
            add_when_list(p, &nw, W_RD, r->params, r->value, &bad_zone); /* line kept */
        } else if (!strcmp(n, "RECURRENCE-ID")) {
            add_when(p, &nw, W_RID, r->params, r->value, &bad_zone); /* line kept */
        } else if (!strcmp(n, "CLASS")) {
            priv = strcmp(r->value, "PUBLIC") != 0; /* PRIVATE, CONFIDENTIAL */
            used = true;                            /* written back from the flag */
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
        p->rg_n = 0;
        if (!p->scan && !p->keep(p, e.raw_off, raw_end - e.raw_off, true)) {
            p->full = true;
        }
        return;
    }
    e.zone = (uint8_t)zone;
    e.raw_len = raw_end - e.raw_off;
    /* Dates, now that the event's zone is known: excluded ones, then RDATEs. */
    int32_t end_day = DBK_NO_DAY;
    int16_t end_min = DBK_UNTIMED;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < nw; i++) {
            when_t w = s_when[i];
            if ((pass == 0) == (w.kind == W_RD)) {
                continue;
            }
            conv(w.zone, zone, &w.day, &w.min);
            if (w.kind == W_END) {
                end_day = w.day;
                end_min = w.min;
            } else if (w.kind == W_RID) {
                p->rid = w.day;
            } else if (*p->ex_n < p->ex_cap) {
                p->ex[(*p->ex_n)++] = w.day;
                if (w.kind == W_EX) {
                    e.ex_n++;
                } else if (e.rd_n < 255) {
                    e.rd_n++;
                }
            } else if (!p->scan) {
                p->full = true;
            }
        }
    }
    if (p->scan) {
        e.ex_i = 0;
    }
    if (p->rid != DBK_NO_DAY) {
        e.flags |= DBK_F_MOVED;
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
        if (parse_rule(&e, rule, &count)) {
            if (count > 0) {
                apply_count(&e, count);
            }
        } else {
            char until[40];
            e.flags |= DBK_F_CUSTOM;
            e.freq = DBK_NONE;
            e.interval = 1;
            e.until = DBK_FOREVER;
            if (dbk_rule_parse(rule, &p->rule, until, sizeof(until)) &&
                (!until[0] || apply_until(&e, until))) {
                e.rule = &p->rule;
                e.freq = map_freq(p->rule.freq);
                if (p->rule.count) {
                    apply_count(&e, p->rule.count);
                }
            } else {
                e.until = DBK_FOREVER; /* not understood: first date only, kept as is */
            }
        }
    }
    if (locked || bad_zone || p->rg_over) {
        e.flags |= DBK_F_LOCKED;
    }
    if (priv) {
        e.flags |= DBK_F_PRIVATE;
    }
    e.shut = shut;
    p->shut = shut;
    if (!had_uid && !p->scan && p->text[DBK_T_UID]) {
        /* An older event: give it an ID (written when the event is next copied). It is
         * made from the index's seed and the event's place, so it is the same each time
         * the event is read. */
        recid_from_seed(s.seed, e.raw_off, p->text[DBK_T_UID], (size_t)p->text_cap[DBK_T_UID]);
        e.flags |= DBK_F_NEWUID;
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
            p->events_seen = true;
            parse_event(p);
        } else if (p->zones_pass && vt_is_begin(r, "VTIMEZONE")) {
            p->late_zone = p->late_zone || p->events_seen;
            if (!p->scan && !p->keep(p, r->start, r->end - r->start, true)) {
                p->full = true;
            }
            parse_vtimezone(p);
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

/* Inserts a moved date into the hidden list of the event whose dates end the array. */
static bool add_hidden(int32_t *arr, int *used, int cap, dbk_event_t *e, int32_t day)
{
    if (*used >= cap || e->hid_n == 255) {
        return false;
    }
    int pos = e->ex_i + e->ex_n + e->hid_n;
    memmove(&arr[pos + 1], &arr[pos], (size_t)e->rd_n * sizeof(int32_t));
    arr[pos] = day;
    e->hid_n++;
    (*used)++;
    return true;
}

static bool repeats(const dbk_event_t *e)
{
    return e->freq != DBK_NONE;
}

/* ---- Database -------------------------------------------------------------------------- */

static uint32_t hash_uid(const char *str);

void dbk_db_close(void)
{
    if (s.rd_open) {
        vt_close(&s.rd);
        s.rd_open = false;
    }
}

static void cache_flush(void)
{
    for (int i = 0; s.cache && i < CACHE_N; i++) {
        s.cache[i].off = UINT32_MAX;
    }
}

static bool keep_event(parse_t *p, dbk_event_t *e)
{
    (void)p;
    (void)e;
    return true;
}

/* An unchanged event's texts and kept lines, read from the file (cached), or NULL. */
static cached_t *event_at(int i)
{
    uint32_t off = s.ev[i].raw_off;
    for (int k = 0; k < CACHE_N; k++) {
        if (s.cache[k].off == off) {
            return &s.cache[k];
        }
    }
    cached_t *c = &s.cache[s.cache_next];
    s.cache_next = (s.cache_next + 1) % CACHE_N;
    c->off = UINT32_MAX;
    if (!s.rd_open) {
        if (vt_open(&s.rd, s_path, s.rd_line, LINE_CAP) < 0) {
            return NULL;
        }
        s.rd_open = true;
        s.rd_next = 0;
    }
    parse_t *pp = s.rd_parse;
    int32_t *ex = s.rd_ex;
    memset(pp, 0, sizeof(*pp));
    pp->r = s.rd;
    int ex_n = 0;
    for (int k = 0; k < DBK_T_COUNT; k++) {
        pp->text[k] = c->text[k];
        pp->text_cap[k] = s_tmp_cap[k];
    }
    pp->ex = ex;
    pp->ex_n = &ex_n;
    pp->ex_cap = WHEN_MAX;
    pp->keep = load_keep;
    pp->event = keep_event;
    pp->rg = c->rg;
    s_zt = &s_db_zones;
    vt_reader_t *r = &pp->r;
    int cal_n = s.cal_n; /* an event read again never adds calendar lines */
    bool ok = (off == s.rd_next || vt_seek(r, off) == 0) && vt_next(r) &&
              vt_is_begin(r, "VEVENT") && r->start == off;
    if (ok) {
        parse_event(pp);
        ok = !pp->broken && !pp->full && s.cal_n == cal_n;
    }
    s.cal_n = cal_n;
    s.rd = pp->r;
    s.rd_next = ok ? r->end : UINT32_MAX;
    if (!ok) {
        LOG_W(TAG, "event at %u could not be read again", (unsigned)off);
        return NULL;
    }
    c->rg_n = pp->rg_n;
    c->rid = pp->rid;
    c->shut = pp->shut;
    c->off = off;
    return c;
}

static bool load_event(parse_t *p, dbk_event_t *e)
{
    if (s.n >= s.cap) {
        return false;
    }
    const char *summary = p->text[DBK_T_SUMMARY];
    e->list = sp_add(&s.pool, &summary, 1);
    if (e->list == SP_NONE) {
        return false;
    }
    e->text = SP_NONE;
    e->uid_hash = hash_uid(p->text[DBK_T_UID]);
    if (e->rule) {
        if (s.rule_n < s.rule_cap) {
            s.rules[s.rule_n] = *e->rule;
            e->rule = &s.rules[s.rule_n++];
        } else {
            e->rule = NULL; /* no room: first date only (the rule is still kept) */
            e->freq = DBK_NONE;
        }
    }
    if (p->rid != DBK_NO_DAY) {
        if (s.ov_n == s.ov_cap) {
            return false; /* more moved dates than half the events: does not fit */
        }
        s.ov[s.ov_n++] = (override_t){s.n, p->rid};
    }
    s.ev[s.n++] = *e;
    return true;
}

static bool skip_event(parse_t *p, dbk_event_t *e)
{
    (void)p;
    (void)e;
    return true;
}

bool dbk_db_init(void)
{
    dbk_db_close();
    memset(&s, 0, sizeof(s));
    s.copy = os_app_alloc_raw(COPY_CAP);
    s.line = os_app_alloc_raw(LINE_CAP);
    s.rd_line = os_app_alloc_raw(LINE_CAP);
    for (int i = 0; i < DBK_T_COUNT; i++) {
        s.tmp[i] = os_app_alloc((size_t)s_tmp_cap[i]);
    }
    s.cal = os_app_alloc(CAL_MAX * sizeof(range_t));
    s.cache = os_app_alloc(CACHE_N * sizeof(cached_t));
    s.cand = os_app_alloc(CAND_MAX * sizeof(int32_t));
    s.rd_parse = os_app_alloc(sizeof(parse_t));
    s.rd_ex = os_app_alloc(WHEN_MAX * sizeof(int32_t));
    for (int k = 0; s.cache && k < CACHE_N; k++) {
        for (int i = 0; i < DBK_T_COUNT; i++) {
            s.cache[k].text[i] = os_app_alloc((size_t)s_tmp_cap[i]);
        }
    }
    size_t room = os_app_heap_free();
    if (!s.line || !s.rd_line || !s.tmp[DBK_T_COUNT - 1] || !s.cal || !s.cache || !s.cand ||
        !s.rd_parse || !s.rd_ex ||
        !s.cache[CACHE_N - 1].text[DBK_T_COUNT - 1] || room < 16384) {
        return false;
    }
    cache_flush();
    room -= 256; /* alignment */
    s.edit.cap = (uint32_t)(room / 8 < EDIT_MAX ? room / 8 : EDIT_MAX);
    s.edit.buf = os_app_alloc_raw(s.edit.cap);
    room = os_app_heap_free() - 128;
    /* Per event: the record, its place by date, about 24 bytes of summary, and some
     * dates and rules. */
    s.cap = (int)(room / (sizeof(dbk_event_t) + sizeof(int32_t) + 24 + 6));
    if (s.cap > INT16_MAX) {
        s.cap = INT16_MAX; /* dbk_db_day() lists events as int16_t */
    }
    s.ev = os_app_alloc_raw((size_t)s.cap * sizeof(dbk_event_t));
    s.byday = os_app_alloc_raw((size_t)s.cap * sizeof(int32_t));
    room = os_app_heap_free() - 128;
    s.ex_cap = (int)(room / 8 / sizeof(int32_t));
    s.rule_cap = (int)(room / 32 / sizeof(dbk_rule_t));
    s.ex = os_app_alloc_raw((size_t)s.ex_cap * sizeof(int32_t));
    s.rules = os_app_alloc_raw((size_t)s.rule_cap * sizeof(dbk_rule_t));
    s.pool.cap = (uint32_t)os_app_heap_free() - 16;
    s.pool.buf = os_app_alloc_raw(s.pool.cap);
    s.writable = s.pool.buf && s.edit.buf && s.byday;
    return s.writable;
}

/* After an unlock, or the key forgotten: private events' summaries and shut marks read
 * again from the file (unchanged events only). */
static void seal_sync(void)
{
    unsigned gen = seal_generation();
    if (s.seal_gen == gen || !s.cache) {
        return;
    }
    s.seal_gen = gen;
    cache_flush();
    for (int i = 0; i < s.n; i++) {
        dbk_event_t *e = &s.ev[i];
        if (!(e->flags & DBK_F_PRIVATE) || e->text != SP_NONE || !e->raw_len) {
            continue;
        }
        const cached_t *c = event_at(i);
        const char *summary = c ? c->text[DBK_T_SUMMARY] : NULL;
        uint32_t list = summary ? sp_add(&s.pool, &summary, 1) : SP_NONE;
        if (list != SP_NONE) {
            e->list = list;
            e->shut = c->shut;
        }
    }
}

static const char *ev_text(int i, int field)
{
    seal_sync();
    const dbk_event_t *e = &s.ev[i];
    if (e->text != SP_NONE) {
        return sp_get(&s.edit, e->text, field);
    }
    if (field == DBK_T_SUMMARY) {
        return sp_get(&s.pool, e->list, 0);
    }
    if (!e->raw_len) {
        return "";
    }
    const cached_t *c = event_at(i);
    return c ? c->text[field] : "";
}

/* Is j's UID `uid` (whose hash is h)? */
static bool uid_is(int j, const char *uid, uint32_t h)
{
    return s.ev[j].uid_hash == h && !strcmp(ev_text(j, DBK_T_UID), uid);
}

/* Hides each moved date (RECURRENCE-ID) from its series. The series is found by the
 * UID's hash (reading every UID back would be slow; the alarm scan does the same). */
static void apply_overrides(void)
{
    static const uint32_t no_uid = 2166136261u; /* hash_uid("") */
    for (int k = 0; k < s.ov_n; k++) {
        int o = s.ov[k].idx;
        uint32_t h = s.ev[o].uid_hash;
        if (h == no_uid) {
            continue;
        }
        for (int j = 0; j < s.n; j++) {
            dbk_event_t *e = &s.ev[j];
            if (j == o || !repeats(e) || (e->flags & DBK_F_MOVED) || e->uid_hash != h) {
                continue;
            }
            int tot = e->ex_n + e->hid_n + e->rd_n;
            if (e->ex_i + tot != (uint32_t)s.ex_n) {
                /* Move its dates to the end of the array first. */
                if (s.ex_n + tot + 1 > s.ex_cap) {
                    break;
                }
                memmove(&s.ex[s.ex_n], &s.ex[e->ex_i], (size_t)tot * sizeof(int32_t));
                e->ex_i = (uint32_t)s.ex_n;
                s.ex_n += tot;
            }
            add_hidden(s.ex, &s.ex_n, s.ex_cap, e, s.ov[k].day);
            break;
        }
    }
}

/* ---- Index ---- */

typedef struct {
    uint32_t n, ex_n, cal_n, rule_n, pool_len, has_version;
    uint32_t seed[4];
} idx_meta_t;

static void index_save(void)
{
    dbx_stamp_t st;
    if (dbx_stamp(DBK_FILE, &st) < 0) {
        return;
    }
    /* With encryption on, private events' summaries never go into the index: saved blank
     * and shut, read again from the file after an unlock (seal_sync). */
    if (seal_enabled()) {
        static const char *const blank = "";
        uint32_t none = SP_NONE;
        for (int i = 0; i < s.n; i++) {
            dbk_event_t *e = &s.ev[i];
            if ((e->flags & DBK_F_PRIVATE) && e->text == SP_NONE) {
                if (none == SP_NONE && (none = sp_add(&s.pool, &blank, 1)) == SP_NONE) {
                    return;
                }
                e->list = none;
                e->shut = 1;
            }
        }
        if (none != SP_NONE) {
            s.seal_gen = 0;
        }
    }
    /* Rules are pointers in memory: saved as their place in the rule array (+1). */
    for (int i = 0; i < s.n; i++) {
        if (s.ev[i].rule) {
            s.ev[i].rule = (const dbk_rule_t *)(uintptr_t)(s.ev[i].rule - s.rules + 1);
        }
    }
    idx_meta_t m = {(uint32_t)s.n,      (uint32_t)s.ex_n, (uint32_t)s.cal_n,
                    (uint32_t)s.rule_n, s.pool.len,       s.has_version,
                    {s.seed[0], s.seed[1], s.seed[2], s.seed[3]}};
    dbx_part_t parts[] = {
        {&m, sizeof(m)},
        {s.ev, (uint32_t)s.n * sizeof(dbk_event_t)},
        {s.ex, (uint32_t)s.ex_n * sizeof(int32_t)},
        {s.cal, (uint32_t)s.cal_n * sizeof(range_t)},
        {s.rules, (uint32_t)s.rule_n * sizeof(dbk_rule_t)},
        {&s_db_zones, sizeof(s_db_zones)},
        {s.pool.buf, s.pool.len},
    };
    int rc = dbx_save_later(IDX_NAME, IDX_TAG, &st, parts, 7);
    for (int i = 0; i < s.n; i++) {
        if (s.ev[i].rule) {
            s.ev[i].rule = &s.rules[(uintptr_t)s.ev[i].rule - 1];
        }
    }
    if (rc < 0) {
        LOG_W(TAG, "index not saved (%d)", rc);
    }
}

static bool index_load(void)
{
    dbx_stamp_t st;
    dbx_reader_t r;
    if (dbx_stamp(DBK_FILE, &st) < 0 || dbx_open(&r, IDX_NAME, IDX_TAG, &st) < 0) {
        return false;
    }
    idx_meta_t m;
    bool ok = r.n == 7 && r.grown_from == 0 && dbx_read(&r, &m, sizeof(m)) == 0 &&
              m.n <= (uint32_t)s.cap && m.ex_n <= (uint32_t)s.ex_cap && m.cal_n <= CAL_MAX &&
              m.rule_n <= (uint32_t)s.rule_cap && m.pool_len <= s.pool.cap &&
              dbx_read(&r, s.ev, m.n * sizeof(dbk_event_t)) == 0 &&
              dbx_read(&r, s.ex, m.ex_n * sizeof(int32_t)) == 0 &&
              dbx_read(&r, s.cal, m.cal_n * sizeof(range_t)) == 0 &&
              dbx_read(&r, s.rules, m.rule_n * sizeof(dbk_rule_t)) == 0 &&
              dbx_read(&r, &s_db_zones, sizeof(s_db_zones)) == 0 &&
              dbx_read(&r, s.pool.buf, m.pool_len) == 0;
    ok = dbx_close(&r) && ok;
    for (uint32_t i = 0; ok && i < m.n; i++) {
        uintptr_t k = (uintptr_t)s.ev[i].rule;
        ok = k <= m.rule_n;
        s.ev[i].rule = k ? &s.rules[k - 1] : NULL;
    }
    if (!ok) {
        memset(&s_db_zones, 0, sizeof(s_db_zones));
        return false;
    }
    s.n = (int)m.n;
    s.ex_n = (int)m.ex_n;
    s.cal_n = (int)m.cal_n;
    s.rule_n = (int)m.rule_n;
    s.pool.len = m.pool_len;
    s.has_version = m.has_version != 0;
    memcpy(s.seed, m.seed, sizeof(s.seed));
    return true;
}

/* Reads the file: only its zones (scan), or its events too. 0 or HAL_FS_E*. */
static int load_pass(parse_t *p, bool scan, bool zones)
{
    int none = 0;
    memset(p, 0, sizeof(*p));
    s.has_version = false;
    int rc = vt_open(&p->r, s_path, s.line, LINE_CAP);
    if (rc < 0) {
        return rc;
    }
    p->scan = scan;
    p->zones_pass = zones;
    p->ex_n = scan ? &none : &s.ex_n;
    p->event = scan ? skip_event : load_event;
    if (!scan) {
        for (int i = 0; i < DBK_T_COUNT; i++) {
            p->text[i] = s.tmp[i];
            p->text_cap[i] = s_tmp_cap[i];
        }
        p->ex = s.ex;
        p->ex_cap = s.ex_cap;
        p->keep = load_keep;
        s.ov = (override_t *)(void *)s.byday;
        s.ov_cap = (int)((size_t)s.cap * sizeof(int32_t) / sizeof(override_t));
        s.day_ok = false;
    }
    parse_file(p);
    vt_close(&p->r);
    p->ex_n = NULL;
    return 0;
}

int dbk_db_load(void)
{
    s_path = DBK_FILE;
    s_foreign = false;
    return dbk_db_load_file(NULL);
}

int dbk_db_load_file(const char *path)
{
    if (path) {
        s_path = path;
        s_foreign = true;
    }
    dbk_db_close();
    cache_flush();
    s.n = s.ex_n = s.cal_n = s.rule_n = s.ov_n = 0;
    s.pool.len = s.edit.len = 0;
    s.has_version = false;
    s.had_file = false;
    s.day_ok = false;
    s.writable = s.pool.buf && s.edit.buf && s.byday;
    s_zt = &s_db_zones;
    memset(s_zt, 0, sizeof(*s_zt));
    if (!s.writable) {
        return 0;
    }
    hal_fs_entry_t st;
    int rc = hal_fs_stat(s_path, &st);
    if (rc == HAL_FS_ENOENT) {
        return 0;
    }
    s.had_file = true;
    s.seal_gen = seal_generation(); /* events read now are read with the key as it is */
    if (rc == 0 && !s_foreign && index_load()) {
        for (int i = 0; i < s.n; i++) {
            if (s.ev[i].shut) {
                s.seal_gen = 0; /* the index has private events blank: read them when asked */
                break;
            }
        }
        LOG_I(TAG, "%d events (index), %u of %u bytes", s.n, (unsigned)s.pool.len,
              (unsigned)s.pool.cap);
        return s.n;
    }
    for (int i = 0; i < 4; i++) {
        s.seed[i] = hal_random();
    }
    /* In one pass when the calendar's time zones come before its events, as programs write
     * them; else (or if anything is wrong) the zones first. */
    parse_t p;
    rc = load_pass(&p, false, true);
    if (rc == 0 && (p.late_zone || p.broken)) {
        s.n = s.ex_n = s.cal_n = s.rule_n = s.ov_n = 0;
        s.pool.len = 0;
        memset(s_zt, 0, sizeof(*s_zt));
        rc = load_pass(&p, true, true);
        rc = rc < 0 ? rc : load_pass(&p, false, false);
    }
    if (rc == HAL_FS_ENOENT) {
        s.had_file = false;
        return 0;
    }
    if (rc < 0) {
        LOG_E(TAG, "cannot read %s (%d); read-only", s_path, rc);
        s.writable = false;
        return 0;
    }
    apply_overrides();
    s.ov_n = 0;
    dbk_db_close();
    if (p.full) {
        LOG_E(TAG, "%s does not fit in memory; %d event(s) shown read-only", s_path, s.n);
        s.writable = false;
    } else if (p.broken) {
        LOG_E(TAG, "%s is not a valid calendar; %d event(s) shown read-only", s_path, s.n);
        s.writable = false;
    }
    if (s_foreign) {
        s.writable = false; /* a subscribed calendar: read only, never indexed */
    } else if (s.writable) {
        index_save();
    } else {
        dbx_drop(IDX_NAME);
    }
    LOG_I(TAG, "%d events (read), %u of %u bytes", s.n, (unsigned)s.pool.len,
          (unsigned)s.pool.cap);
    return s.n;
}

bool dbk_db_writable(void)
{
    return s.writable;
}

int dbk_db_count(void)
{
    seal_sync();
    return s.n;
}

dbk_event_t *dbk_db_get(int i)
{
    seal_sync();
    return (i >= 0 && i < s.n) ? &s.ev[i] : NULL;
}

const char *dbk_db_text(int i, int field)
{
    return (i >= 0 && i < s.n && field >= 0 && field < DBK_T_COUNT) ? ev_text(i, field) : "";
}

static bool set_texts(dbk_event_t *e, const char *uid, const char *summary, const char *note,
                      const char *rule, const char *people, const char *sound)
{
    const char *t[DBK_T_COUNT] = {uid, summary, note, rule, people, sound};
    uint32_t off = sp_add(&s.edit, t, DBK_T_COUNT);
    uint32_t list = off != SP_NONE ? sp_add(&s.pool, &summary, 1) : SP_NONE;
    if (list == SP_NONE) {
        return false;
    }
    e->text = off;
    e->list = list;
    e->uid_hash = hash_uid(uid ? uid : "");
    e->flags |= DBK_F_DIRTY;
    s.day_ok = false; /* the event's dates may have been changed with it */
    return true;
}

bool dbk_db_set_text(int i, const char *summary, const char *note)
{
    dbk_event_t *e = dbk_db_get(i);
    if (!e || e->shut) { /* shut: its texts read "" (os/seal.h) */
        return false;
    }
    /* Copy first: the old strings may be in the read cache or the pools. */
    char uid[UID_MAX], rule[RRULE_MAX], people[PEOPLE_TEXT], sound[ALERTSND_SPEC];
    snprintf(people, sizeof(people), "%s", ev_text(i, DBK_T_PEOPLE));
    snprintf(uid, sizeof(uid), "%s", ev_text(i, DBK_T_UID));
    snprintf(rule, sizeof(rule), "%s", ev_text(i, DBK_T_RRULE));
    snprintf(sound, sizeof(sound), "%s", ev_text(i, DBK_T_SOUND));
    return set_texts(e, uid, summary, note, rule, people, sound);
}

bool dbk_db_set_people(int i, const char *people)
{
    dbk_event_t *e = dbk_db_get(i);
    if (!e || e->shut) {
        return false;
    }
    /* (All of one event: its texts stay where they are while the run is added.) */
    const char *t[DBK_T_COUNT] = {ev_text(i, DBK_T_UID),   ev_text(i, DBK_T_SUMMARY),
                                  ev_text(i, DBK_T_NOTE),  ev_text(i, DBK_T_RRULE),
                                  people,                  ev_text(i, DBK_T_SOUND)};
    uint32_t off = sp_add(&s.edit, t, DBK_T_COUNT);
    if (off == SP_NONE) {
        return false;
    }
    e->text = off;
    e->flags |= DBK_F_DIRTY;
    return true;
}

bool dbk_db_set_sound(int i, const char *sound)
{
    dbk_event_t *e = dbk_db_get(i);
    if (!e || e->shut) {
        return false;
    }
    if (!strcmp(ev_text(i, DBK_T_SOUND), sound ? sound : "")) {
        return true; /* the same: the event is not changed for it */
    }
    const char *t[DBK_T_COUNT] = {ev_text(i, DBK_T_UID),    ev_text(i, DBK_T_SUMMARY),
                                  ev_text(i, DBK_T_NOTE),   ev_text(i, DBK_T_RRULE),
                                  ev_text(i, DBK_T_PEOPLE), sound ? sound : ""};
    uint32_t off = sp_add(&s.edit, t, DBK_T_COUNT);
    if (off == SP_NONE) {
        return false;
    }
    e->text = off;
    e->flags |= DBK_F_DIRTY;
    return true;
}

int dbk_db_add(const dbk_event_t *proto, const char *summary, const char *note)
{
    if (s.n >= s.cap) {
        return -1;
    }
    dbk_event_t e = *proto;
    e.raw_off = e.raw_len = 0;
    e.ex_i = e.ex_n = 0;
    e.hid_n = e.rd_n = 0;
    e.rule = NULL;
    e.flags = (uint8_t)((e.flags & (DBK_F_NEWRULE | DBK_F_PRIVATE)) | DBK_F_DIRTY);
    e.zone = DBK_ZONE_FLOAT;
    if (e.start != DBK_UNTIMED && tz_device_chosen()) {
        /* Same wall time: the device's zone is the local time the form showed. */
        int z = zone_find(tz_zones[tz_device_index()].id);
        e.zone = (uint8_t)(z < 0 ? DBK_ZONE_FLOAT : z);
    }
    char uid[RECID_LEN + 1];
    recid_new(uid, sizeof(uid));
    if (!set_texts(&e, uid, summary, note, "", "", "")) {
        return -1;
    }
    e.flags |= DBK_F_NEWRULE;
    s.ev[s.n] = e;
    s.day_ok = false;
    return s.n++;
}

static void remove_at(int i)
{
    memmove(&s.ev[i], &s.ev[i + 1], (size_t)(s.n - i - 1) * sizeof(s.ev[0]));
    s.n--;
    s.day_ok = false;
}

/* Moved date i goes: its series leaves the date it stood for out from now on. Without
 * that the date would come back where it was before it was moved. */
static void exclude_moved(int i)
{
    const cached_t *c = s.ev[i].raw_len ? event_at(i) : NULL;
    int32_t day = c ? c->rid : DBK_NO_DAY;
    char uid[UID_MAX];
    snprintf(uid, sizeof(uid), "%s", ev_text(i, DBK_T_UID));
    if (day == DBK_NO_DAY || !uid[0]) {
        return;
    }
    uint32_t h = s.ev[i].uid_hash;
    for (int j = 0; j < s.n; j++) {
        dbk_event_t *e = &s.ev[j];
        /* (A locked series is kept as it is in the file.) */
        if (!repeats(e) || (e->flags & (DBK_F_MOVED | DBK_F_LOCKED)) || !uid_is(j, uid, h)) {
            continue;
        }
        /* It is in the hidden dates, which follow the excluded ones: change places with
         * the first of them, and count that as excluded. */
        int32_t *hid = &s.ex[e->ex_i + e->ex_n];
        for (int k = 0; k < e->hid_n; k++) {
            if (hid[k] == day) {
                hid[k] = hid[0];
                hid[0] = day;
                e->hid_n--;
                e->ex_n++;
                e->flags |= DBK_F_DIRTY;
                return;
            }
        }
    }
}

void dbk_db_remove(int i)
{
    dbk_event_t *e = dbk_db_get(i);
    if (!e) {
        return;
    }
    bool series = repeats(e) || (e->flags & DBK_F_CUSTOM);
    if (e->flags & DBK_F_MOVED) {
        exclude_moved(i);
    }
    char uid[UID_MAX];
    snprintf(uid, sizeof(uid), "%s", ev_text(i, DBK_T_UID));
    uint32_t h = e->uid_hash;
    remove_at(i);
    for (int j = s.n - 1; series && uid[0] && j >= 0; j--) {
        if ((s.ev[j].flags & DBK_F_MOVED) && uid_is(j, uid, h)) {
            remove_at(j);
        }
    }
}

int dbk_db_reseal(void)
{
    seal_sync();
    int n = 0;
    for (int i = 0; i < s.n; i++) {
        dbk_event_t *e = &s.ev[i];
        if (!(e->flags & DBK_F_PRIVATE)) {
            continue;
        }
        if (e->shut) {
            return -1;
        }
        if (e->text == SP_NONE) {
            char uid[UID_MAX], summary[DBK_TEXT_MAX], rule[RRULE_MAX], people[PEOPLE_TEXT];
            char sound[ALERTSND_SPEC];
            static char note[DBK_NOTE_MAX + 1];
            snprintf(uid, sizeof(uid), "%s", ev_text(i, DBK_T_UID));
            snprintf(summary, sizeof(summary), "%s", ev_text(i, DBK_T_SUMMARY));
            snprintf(note, sizeof(note), "%s", ev_text(i, DBK_T_NOTE));
            snprintf(rule, sizeof(rule), "%s", ev_text(i, DBK_T_RRULE));
            snprintf(people, sizeof(people), "%s", ev_text(i, DBK_T_PEOPLE));
            snprintf(sound, sizeof(sound), "%s", ev_text(i, DBK_T_SOUND));
            if (!set_texts(e, uid, summary, note, rule, people, sound)) {
                return -1;
            }
        }
        n++;
    }
    return n;
}

int dbk_db_find_uid(const char *uid)
{
    uint32_t h = hash_uid(uid);
    int moved = -1;
    for (int i = 0; *uid && i < s.n; i++) {
        if (uid_is(i, uid, h)) {
            if (!(s.ev[i].flags & DBK_F_MOVED)) {
                return i;
            }
            moved = moved < 0 ? i : moved;
        }
    }
    return moved;
}

bool dbk_db_exclude(int i, int32_t day)
{
    dbk_event_t *e = dbk_db_get(i);
    int32_t occ = day;
    if (!e || e->shut) {
        return false;
    }
    dbk_occurs(e, s.ex, day, NULL, &occ);
    int tot = e->ex_n + e->hid_n + e->rd_n;
    if (s.ex_n + tot + 1 > s.ex_cap) {
        return false;
    }
    /* Copy the event's dates to the end, with the new exclusion after the others. */
    int at = s.ex_n;
    memmove(&s.ex[at], &s.ex[e->ex_i], (size_t)e->ex_n * sizeof(int32_t));
    s.ex[at + e->ex_n] = occ;
    memmove(&s.ex[at + e->ex_n + 1], &s.ex[e->ex_i + e->ex_n],
            (size_t)(e->hid_n + e->rd_n) * sizeof(int32_t));
    e->ex_i = (uint32_t)at;
    e->ex_n++;
    s.ex_n = at + tot + 1;
    e->flags |= DBK_F_DIRTY;
    s.day_ok = false;
    return true;
}

/* Shows only on its own date (give or take the zone): no repeat, one day, no RDATE. */
static bool single_date(const dbk_event_t *e)
{
    return e->freq == DBK_NONE && !(e->flags & DBK_F_CUSTOM) && e->rd_n == 0 &&
           (e->start != DBK_UNTIMED || e->span <= 1);
}

static int by_date(const void *a, const void *b)
{
    int32_t x = *(const int32_t *)a, y = *(const int32_t *)b;
    int32_t dx = s.ev[x].day, dy = s.ev[y].day;
    return dx != dy ? (dx < dy ? -1 : 1) : (x < y ? -1 : x > y);
}

static void build_byday(void)
{
    s.n_simple = s.n_other = 0;
    for (int i = 0; i < s.n; i++) {
        if (single_date(&s.ev[i])) {
            s.byday[s.n_simple++] = i;
        } else {
            s.byday[s.n - 1 - s.n_other++] = i; /* at the back, in reverse */
        }
    }
    qsort(s.byday, (size_t)s.n_simple, sizeof(int32_t), by_date);
    s.day_ok = true;
}

static int by_index(const void *a, const void *b)
{
    int32_t x = *(const int32_t *)a, y = *(const int32_t *)b;
    return x < y ? -1 : x > y;
}

int dbk_db_day(int32_t day, int16_t *out, int16_t *start, int cap)
{
    static int16_t keys[128];
    int32_t *cand = s.cand;
    if (cap > 128) {
        cap = 128;
    }
    if (!s.day_ok) {
        build_byday();
    }
    /* Candidates: single-date events from two days before to two days after (zones
     * differ by up to 26 hours), and every other event; then in file order, so events
     * at the same time keep their order. */
    int lo = 0, hi = s.n_simple;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (s.ev[s.byday[mid]].day < day - 2) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    int nc = 0;
    bool all = false;
    for (int k = lo; k < s.n_simple && s.ev[s.byday[k]].day <= day + 2; k++) {
        if (nc == CAND_MAX) {
            all = true; /* a very busy day: look at every event */
            break;
        }
        cand[nc++] = s.byday[k];
    }
    for (int k = 0; !all && k < s.n_other; k++) {
        if (nc == CAND_MAX) {
            all = true;
            break;
        }
        cand[nc++] = s.byday[s.n - 1 - k];
    }
    if (all) {
        nc = s.n;
    } else {
        qsort(cand, (size_t)nc, sizeof(int32_t), by_index);
    }
    int n = 0;
    for (int c = 0; c < nc && n < cap; c++) {
        int i = all ? c : cand[c];
        int16_t key;
        if (!dbk_occurs(&s.ev[i], s.ex, day, &key, NULL)) {
            continue;
        }
        /* Insert: untimed first (file order), then by start time. */
        int j = n;
        while (j > 0 && keys[j - 1] > key) {
            out[j] = out[j - 1];
            keys[j] = keys[j - 1];
            j--;
        }
        out[j] = (int16_t)i;
        keys[j] = key;
        n++;
    }
    if (start) {
        memcpy(start, keys, (size_t)n * sizeof(int16_t));
    }
    return n;
}

static void shift_times(dbk_event_t *e, bool to_local)
{
    if (e->start == DBK_UNTIMED || e->zone == DBK_ZONE_FLOAT) {
        return;
    }
    int32_t d = e->day;
    int16_t m = e->start;
    if (to_local) {
        conv(e->zone, DBK_ZONE_FLOAT, &d, &m);
    } else {
        conv(DBK_ZONE_FLOAT, e->zone, &d, &m);
    }
    e->end = (int16_t)(e->end - e->start + m);
    e->day = d;
    e->start = m;
}

void dbk_to_local(dbk_event_t *e)
{
    shift_times(e, true);
}

void dbk_from_local(dbk_event_t *e)
{
    shift_times(e, false);
}

const char *dbk_zone_name(const dbk_event_t *e)
{
    const zone_t *z = zone_at(e->zone);
    return z ? z->id : "";
}

/* ---- Saving ---------------------------------------------------------------------------- */

/* "DTSTART" / "DTSTART;TZID=Europe/Paris" for a timed event. */
static void when_prop(char *out, int cap, const char *prop, const dbk_event_t *e)
{
    zone_t *z = zone_at(e->zone);
    if (z) {
        bool quote = strpbrk(z->id, ":;,") != NULL;
        snprintf(out, (size_t)cap, quote ? "%s;TZID=\"%s\"" : "%s;TZID=%s", prop, z->id);
        if (!z->in_file) {
            z->write = true; /* the calendar needs its VTIMEZONE */
        }
    } else {
        snprintf(out, (size_t)cap, "%s", prop);
    }
}

static void when_value(char *out, int cap, const dbk_event_t *e, int32_t day, int min)
{
    fmt_when(out, cap, day, min);
    if (e->zone == DBK_ZONE_UTC) {
        size_t n = strlen(out);
        snprintf(out + n, (size_t)cap - n, "Z");
    }
}

/* An unchanged event as stored; one that had no UID gets its UID line after BEGIN. */
static void copy_event(fs_writer_t *w, vt_copy_t *c, const dbk_event_t *e)
{
    if (!(e->flags & DBK_F_NEWUID) || e->begin_len >= e->raw_len) {
        vt_copy(c, w, e->raw_off, e->raw_len);
        return;
    }
    vt_copy(c, w, e->raw_off, e->begin_len);
    char uid[RECID_LEN + 1];
    recid_from_seed(s.seed, e->raw_off, uid, sizeof(uid)); /* as event_at() reads it */
    fs_writer_puts(w, "UID:");
    fs_writer_puts(w, uid); /* ours: nothing to escape */
    fs_writer_puts(w, e->flags & DBK_F_LF ? "\n" : "\r\n"); /* as the file has it */
    vt_copy(c, w, e->raw_off + e->begin_len, e->raw_len - e->begin_len);
}

static void write_event(fs_writer_t *w, vt_copy_t *c, int i)
{
    const dbk_event_t *e = &s.ev[i];
    char a[40], b[40], prop[TZID_MAX + 24];
    /* Its kept lines (and the texts of an event changed in place, not through set_text)
     * are read from the file it came from; the read cache holds them while it is
     * written. */
    const cached_t *from = e->raw_len ? event_at(i) : NULL;
    const char *uid = ev_text(i, DBK_T_UID);
    vt_put_raw(w, "BEGIN", "VEVENT");
    vt_seal_record(s.seal_write && (e->flags & DBK_F_PRIVATE) && seal_enabled());
    vt_put_text(w, "UID", uid);
    /* With no METHOD, DTSTAMP is when the event last changed (RFC 5545 3.8.7.2); calendar
     * programs read LAST-MODIFIED for that, so both are written. */
    fmt_utc(a, sizeof(a), hal_rtc_get());
    vt_put_raw(w, "DTSTAMP", a);
    if (recid_format_basic(recid_now(), a, sizeof(a))) {
        vt_put_raw(w, "LAST-MODIFIED", a);
    }
    bool untimed = e->start == DBK_UNTIMED;
    if (untimed) {
        fmt_date(a, sizeof(a), e->day);
        fmt_date(b, sizeof(b), e->day + (e->span ? e->span : 1));
        vt_put_raw(w, "DTSTART;VALUE=DATE", a);
        vt_put_raw(w, "DTEND;VALUE=DATE", b);
    } else {
        when_value(a, sizeof(a), e, e->day, e->start);
        when_value(b, sizeof(b), e, e->day, e->end);
        when_prop(prop, sizeof(prop), "DTSTART", e);
        vt_put_raw(w, prop, a);
        when_prop(prop, sizeof(prop), "DTEND", e);
        vt_put_raw(w, prop, b);
    }
    vt_put_text(w, "SUMMARY", ev_text(i, DBK_T_SUMMARY));
    if (e->flags & DBK_F_PRIVATE) {
        vt_put_raw(w, "CLASS", "PRIVATE");
    }
    const char *note = ev_text(i, DBK_T_NOTE);
    if (*note) {
        vt_put_text(w, "DESCRIPTION", note);
    }
    char who[RECID_MAX], name[PERSON_NAME];
    for (int k = 0; people_get(ev_text(i, DBK_T_PEOPLE), k, who, name); k++) {
        char line[RECID_MAX + 32];
        snprintf(line, sizeof(line), who[0] ? "CONTACT;X-ALMANAC-UID=\"%s\"" : "CONTACT", who);
        vt_put_text(w, line, name);
    }
    const char *rule = ev_text(i, DBK_T_RRULE);
    if (!(e->flags & DBK_F_NEWRULE) && *rule) {
        vt_put_raw(w, "RRULE", rule);
    } else if (e->freq != DBK_NONE) {
        char r[RRULE_MAX];
        build_rule(e, r, sizeof(r));
        vt_put_raw(w, "RRULE", r);
    }
    if (e->ex_n) {
        vt_out_t o;
        if (untimed) {
            snprintf(prop, sizeof(prop), "EXDATE;VALUE=DATE");
        } else {
            when_prop(prop, sizeof(prop), "EXDATE", e);
        }
        vt_begin(&o, w, prop);
        for (int k = 0; k < e->ex_n; k++) {
            if (untimed) {
                fmt_date(a, sizeof(a), s.ex[e->ex_i + k]);
            } else {
                when_value(a, sizeof(a), e, s.ex[e->ex_i + k], e->start);
            }
            if (k) {
                vt_raw(&o, ",");
            }
            vt_raw(&o, a);
        }
        vt_end(&o);
    }
    for (int k = 0; from && k < from->rg_n; k++) {
        if (seal_enabled()) { /* sealed or opened with the event */
            vt_copy_lines(c, w, DBK_FILE, from->rg[k].off, from->rg[k].len, s.line, LINE_CAP);
        } else {
            vt_copy(c, w, from->rg[k].off, from->rg[k].len);
        }
    }
    if (e->alarm != DBK_NO_ALARM) {
        vt_put_raw(w, "BEGIN", "VALARM");
        vt_put_raw(w, "ACTION", "DISPLAY");
        vt_put_text(w, "DESCRIPTION", ev_text(i, DBK_T_SUMMARY));
        if (e->alarm == 0) {
            snprintf(a, sizeof(a), "PT0S");
        } else if (e->alarm % 1440 == 0) {
            snprintf(a, sizeof(a), "-P%dD", e->alarm / 1440);
        } else {
            snprintf(a, sizeof(a), "-PT%dM", e->alarm);
        }
        vt_put_raw(w, "TRIGGER", a);
        if (ev_text(i, DBK_T_SOUND)[0]) { /* our own: others keep it and play theirs */
            vt_put_text(w, "X-ALMANAC-SOUND", ev_text(i, DBK_T_SOUND));
        }
        vt_put_raw(w, "END", "VALARM");
    }
    vt_seal_record(false);
    vt_put_raw(w, "END", "VEVENT");
}

static void fmt_offset(char *out, int cap, int east)
{
    int a = east < 0 ? -east : east;
    snprintf(out, (size_t)cap, "%c%02d%02d", east < 0 ? '-' : '+', a / 60, a % 60);
}

/* One STANDARD/DAYLIGHT block for a yearly change, starting in 1970. */
static void write_change(fs_writer_t *w, const char *kind, int from, int to, const tz_change_t *c)
{
    char a[40], rule[96];
    int k = floor_div(c->minute, 1440); /* changes at "24:00" or "26:00" move a day on */
    int minute = c->minute - k * 1440;
    int wd = ((c->wday + k) % 7 + 7) % 7;
    int dim = dt_days_in_month(1970, c->month);
    /* The day in 1970, then the rule as "weekday on or after day N" when shifted. */
    int base;
    if (c->after > 0) {
        base = c->after;
    } else {
        base = c->week == 5 ? dim - 6 : (c->week - 1) * 7 + 1;
    }
    int lo = base + k;
    int d = lo + (wd - dt_weekday(1970, c->month, lo < 1 ? 1 : lo > dim ? dim : lo) + 7) % 7;
    int n = snprintf(rule, sizeof(rule), "FREQ=YEARLY;BYMONTH=%d;", c->month);
    if (k == 0 && c->after == 0) {
        snprintf(rule + n, sizeof(rule) - (size_t)n, "BYDAY=%d%s", c->week == 5 ? -1 : c->week,
                 s_wd_code[wd]);
    } else {
        n += snprintf(rule + n, sizeof(rule) - (size_t)n, "BYMONTHDAY=");
        bool first = true;
        for (int i = lo; i < lo + 7; i++) {
            if (i >= 1 && i <= 31) {
                n += snprintf(rule + n, sizeof(rule) - (size_t)n, "%s%d", first ? "" : ",", i);
                first = false;
            }
        }
        snprintf(rule + n, sizeof(rule) - (size_t)n, ";BYDAY=%s", s_wd_code[wd]);
    }
    vt_put_raw(w, "BEGIN", kind);
    fmt_when(a, sizeof(a), dt_days_from_civil(1970, c->month, 1) + d - 1, minute);
    vt_put_raw(w, "DTSTART", a);
    fmt_offset(a, sizeof(a), from);
    vt_put_raw(w, "TZOFFSETFROM", a);
    fmt_offset(a, sizeof(a), to);
    vt_put_raw(w, "TZOFFSETTO", a);
    vt_put_raw(w, "RRULE", rule);
    vt_put_raw(w, "END", kind);
}

static void write_vtimezone(fs_writer_t *w, const zone_t *z)
{
    char a[16];
    vt_put_raw(w, "BEGIN", "VTIMEZONE");
    vt_put_raw(w, "TZID", z->id);
    if (z->rule.has_dst) {
        write_change(w, "DAYLIGHT", z->rule.std, z->rule.dst, &z->rule.to_dst);
        write_change(w, "STANDARD", z->rule.dst, z->rule.std, &z->rule.to_std);
    } else {
        vt_put_raw(w, "BEGIN", "STANDARD");
        vt_put_raw(w, "DTSTART", "19700101T000000");
        fmt_offset(a, sizeof(a), z->rule.std);
        vt_put_raw(w, "TZOFFSETFROM", a);
        vt_put_raw(w, "TZOFFSETTO", a);
        vt_put_raw(w, "END", "STANDARD");
    }
    vt_put_raw(w, "END", "VTIMEZONE");
}

/* Packs the summaries and the date array (changes leave old copies behind). */
static int by_list(const void *a, const void *b)
{
    uint32_t x = s.ev[*(const int32_t *)a].list, y = s.ev[*(const int32_t *)b].list;
    return x < y ? -1 : x > y;
}

static int by_ex(const void *a, const void *b)
{
    uint32_t x = s.ev[*(const int32_t *)a].ex_i, y = s.ev[*(const int32_t *)b].ex_i;
    return x < y ? -1 : x > y;
}

/* `order`: room for s.n indexes (the by-date list, rebuilt afterwards). */
static void pack(int32_t *order)
{
    s.day_ok = false;
    /* Summaries. */
    for (int i = 0; i < s.n; i++) {
        order[i] = i;
    }
    qsort(order, (size_t)s.n, sizeof(order[0]), by_list);
    uint32_t to = 0;
    for (int k = 0; k < s.n; k++) {
        dbk_event_t *e = &s.ev[order[k]];
        uint32_t len = (uint32_t)strlen(s.pool.buf + e->list) + 1;
        memmove(s.pool.buf + to, s.pool.buf + e->list, len);
        e->list = to;
        to += len;
    }
    s.pool.len = to;
    /* Dates (an event's dates are one run: excluded, moved, RDATE). */
    for (int i = 0; i < s.n; i++) {
        order[i] = i;
    }
    qsort(order, (size_t)s.n, sizeof(order[0]), by_ex);
    to = 0;
    for (int k = 0; k < s.n; k++) {
        dbk_event_t *e = &s.ev[order[k]];
        uint32_t tot = (uint32_t)e->ex_n + e->hid_n + e->rd_n;
        if (tot) {
            memmove(&s.ex[to], &s.ex[e->ex_i], tot * sizeof(int32_t));
        }
        e->ex_i = tot ? to : 0;
        to += tot;
    }
    s.ex_n = (int)to;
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
    for (int i = 0; i < s_db_zones.n; i++) {
        s_db_zones.z[i].write = false;
    }
    /* Where everything lands in the new file, to update the index without reading the
     * file again: each event's start (in the by-date list, rebuilt afterwards), each
     * calendar range and the event it was written before (an event ends where the next
     * thing starts), the VERSION lines and the VTIMEZONEs we add. */
    uint32_t *at = (uint32_t *)s.byday;
    s.day_ok = false;
    uint32_t cal_at[CAL_MAX], zone_at_[ZONES_MAX], zone_len[ZONES_MAX];
    int cal_before[CAL_MAX];
    uint32_t events_end = 0, ver_at = 0, ver_len = 0;
    fs_writer_t w;
    if (late_writer_open(&w, DBK_FILE) == 0) {
        vt_put_raw(&w, "BEGIN", "VCALENDAR");
        if (!s.has_version) {
            ver_at = w.total;
            vt_put_raw(&w, "VERSION", "2.0");
            vt_put_raw(&w, "PRODID", "-//Almanac//Date Book//EN");
            ver_len = w.total - ver_at;
        }
        int ci = 0;
        c.buf = s.copy;
        c.cap = s.copy ? COPY_CAP : 0;
        uint32_t run = 0, run_len = 0; /* unchanged events next to each other, not copied yet */
        seal_sync();
        s.seal_write = true;
        for (int i = 0; i < s.n; i++) {
            const dbk_event_t *e = &s.ev[i];
            bool same = e->raw_len && !(e->flags & (DBK_F_DIRTY | DBK_F_NEWUID));
            if (run_len && !(same && e->raw_off == run + run_len)) {
                vt_copy(&c, &w, run, run_len); /* (so what is next to it has no calendar line before it) */
                run_len = 0;
            }
            while (e->raw_len && ci < s.cal_n && s.cal[ci].off < e->raw_off) {
                cal_at[ci] = w.total;
                cal_before[ci] = i;
                vt_copy(&c, &w, s.cal[ci].off, s.cal[ci].len);
                ci++;
            }
            at[i] = w.total + run_len;
            if (same) {
                run = run_len ? run : e->raw_off;
                run_len += e->raw_len;
            } else if (e->raw_len && (!(e->flags & DBK_F_DIRTY) || e->shut)) {
                if (e->flags & DBK_F_DIRTY) { /* its texts read "": never written from them */
                    LOG_W(TAG, "a sealed event changed while locked: kept as it was");
                }
                copy_event(&w, &c, e);
            } else {
                write_event(&w, &c, i);
            }
        }
        s.seal_write = false;
        if (run_len) {
            vt_copy(&c, &w, run, run_len);
        }
        events_end = w.total;
        for (; ci < s.cal_n; ci++) {
            cal_at[ci] = w.total;
            cal_before[ci] = s.n;
            vt_copy(&c, &w, s.cal[ci].off, s.cal[ci].len);
        }
        for (int i = 0; i < s_db_zones.n; i++) {
            zone_len[i] = 0;
            if (s_db_zones.z[i].write && s_db_zones.z[i].known) {
                zone_at_[i] = w.total;
                write_vtimezone(&w, &s_db_zones.z[i]);
                zone_len[i] = w.total - zone_at_[i];
            }
        }
        vt_put_raw(&w, "END", "VCALENDAR");
    }
    vt_copy_close(&c);
    dbk_db_close(); /* before the new file replaces it */
    int rc = fs_writer_commit(&w);
    if (rc < 0) {
        return rc;
    }
    s.had_file = true;
    cache_flush();
    int old_cal = s.cal_n;
    /* The calendar's own lines: VERSION/PRODID we added, the kept ones, the VTIMEZONEs
     * we added (all in file order). */
    range_t cal[CAL_MAX];
    int cn = 0;
    if (ver_len) {
        cal[cn++] = (range_t){ver_at, ver_len};
        s.has_version = true;
    }
    for (int k = 0; k < s.cal_n && cn < CAL_MAX; k++) {
        if (cn > 0 && cal[cn - 1].off + cal[cn - 1].len == cal_at[k]) {
            cal[cn - 1].len += s.cal[k].len;
        } else {
            cal[cn++] = (range_t){cal_at[k], s.cal[k].len};
        }
    }
    bool ok = true;
    for (int i = 0; i < s_db_zones.n; i++) {
        if (zone_len[i]) {
            s_db_zones.z[i].in_file = true;
            s_db_zones.z[i].write = false;
            if (cn > 0 && cal[cn - 1].off + cal[cn - 1].len == zone_at_[i]) {
                cal[cn - 1].len += zone_len[i];
            } else if (cn < CAL_MAX) {
                cal[cn++] = (range_t){zone_at_[i], zone_len[i]};
            } else {
                ok = false;
            }
        }
    }
    memcpy(s.cal, cal, (size_t)cn * sizeof(range_t));
    s.cal_n = cn;
    /* Events: where each was written. A written event is now as write_event() made it. */
    int nc = 0; /* calendar ranges written before event i + 1 */
    for (int i = 0; i < s.n; i++) {
        dbk_event_t *e = &s.ev[i];
        bool written = !e->raw_len || (e->flags & DBK_F_DIRTY);
        while (nc < old_cal && cal_before[nc] <= i) {
            nc++;
        }
        uint32_t end = i + 1 == s.n                                ? events_end
                       : (nc < old_cal && cal_before[nc] == i + 1) ? cal_at[nc]
                                                                    : at[i + 1];
        e->raw_off = at[i];
        e->raw_len = end - at[i];
        if (written) {
            e->text = SP_NONE;
            e->begin_len = 14; /* "BEGIN:VEVENT\r\n" */
            if (e->flags & DBK_F_NEWRULE) {
                e->flags &= (uint8_t)~DBK_F_CUSTOM; /* our RRULE: one the form edits */
                e->rule = NULL;
            }
            e->flags &= (uint8_t)~(DBK_F_DIRTY | DBK_F_NEWRULE | DBK_F_NEWUID | DBK_F_LF);
            /* Fields that mean nothing here, as reading the file sets them. */
            if (e->start == DBK_UNTIMED) {
                e->end = 0;
            }
            if (e->freq == DBK_NONE && !(e->flags & DBK_F_CUSTOM)) {
                e->interval = 1;
                e->wdays = 0;
                e->mweek = 0;
                e->until = DBK_FOREVER;
            }
        } else {
            e->flags &= (uint8_t)~DBK_F_NEWUID; /* its UID line is in the file now */
        }
    }
    s.edit.len = 0;
    s.day_ok = false;
    if (!ok) {
        dbk_db_load(); /* should not happen: read it all again */
        return 0;
    }
    pack(s.byday);
    index_save();
    return 0;
}

/* ---- Alarm scan ------------------------------------------------------------------------ */

static struct {
    uint32_t uid;
    int32_t day;
} s_scan_ov[SCAN_OV];
static int s_scan_ov_n;

static uint32_t hash_uid(const char *str)
{
    uint32_t h = 2166136261u;
    while (*str) {
        h = (h ^ (uint8_t)*str++) * 16777619u;
    }
    return h;
}

static bool scan_note_moved(parse_t *p, dbk_event_t *e)
{
    (void)e;
    if (p->rid != DBK_NO_DAY && s_scan_ov_n < SCAN_OV) {
        s_scan_ov[s_scan_ov_n].uid = hash_uid(p->text[DBK_T_UID]);
        s_scan_ov[s_scan_ov_n].day = p->rid;
        s_scan_ov_n++;
    }
    *p->ex_n = 0;
    return true;
}

/* The event's next alarm, if it is the earliest so far (and its label). */
static void scan_alarm(parse_t *p, const dbk_event_t *e, const int32_t *ex, const char *summary)
{
    int64_t t = dbk_next_alarm(e, ex, p->now);
    if (t >= 0 && t == p->best) {
        p->same++;
    } else if (t >= 0 && (p->best < 0 || t < p->best)) {
        p->best = t;
        p->same = 0;
        p->best_off = e->raw_off;
        p->best_len = e->raw_len;
        /* "Summary\n10:00 am" (or the date for an untimed event): the alert's text. */
        dt_t when;
        dt_from_secs(tz_local(t + (int64_t)e->alarm * 60), &when);
        char tm[20];
        if (e->start == DBK_UNTIMED) {
            dt_format_date_wday(when.year, when.month, when.day, tm, sizeof(tm));
        } else {
            dt_format_time(when.hour, when.min, tm, sizeof(tm));
        }
        snprintf(p->summary, sizeof(p->summary), "%s",
                 summary[0] ? summary : "Event");
        snprintf(p->when, sizeof(p->when), "%s", tm);
    }
}

static bool scan_event(parse_t *p, dbk_event_t *e)
{
    if (repeats(e) && !(e->flags & DBK_F_MOVED) && s_scan_ov_n) {
        uint32_t h = hash_uid(p->text[DBK_T_UID]);
        for (int i = 0; i < s_scan_ov_n; i++) {
            if (s_scan_ov[i].uid == h) {
                add_hidden(p->ex, p->ex_n, p->ex_cap, e, s_scan_ov[i].day);
            }
        }
    }
    scan_alarm(p, e, p->ex, p->text[DBK_T_SUMMARY]);
    *p->ex_n = 0; /* dates are per event here */
    return true;
}
static uint32_t s_scan_off, s_scan_len; /* the last scan's event: dbk_scan_alarm_sound() */
static char s_scan_line[SCAN_LINE];      /* the scan's lines, then the sound's */

static int64_t scan_label(const parse_t *p, char *label, int cap)
{
    s_scan_off = p->best >= 0 ? p->best_off : 0;
    s_scan_len = p->best >= 0 ? p->best_len : 0;
    if (p->best >= 0) {
        char more[8] = "";
        if (p->same) {
            snprintf(more, sizeof(more), " +%d", p->same);
        }
        snprintf(label, (size_t)cap, "%s%s\n%s", p->summary, more, p->when);
    }
    return p->best;
}

/* Over the index, where it is in memory, instead of the whole file. False: there is none. */
static bool scan_index(parse_t *p)
{
    enum { META, EV, EX, CAL, RULES, ZONES, POOL, PARTS };
    const void *part[PARTS];
    uint32_t len[PARTS];
    dbx_stamp_t st;
    idx_meta_t m;
    if (dbx_stamp(DBK_FILE, &st) < 0 || !dbx_map(IDX_NAME, IDX_TAG, &st, part, len, PARTS) ||
        len[META] != sizeof(m)) {
        return false;
    }
    memcpy(&m, part[META], sizeof(m));
    const char *pool = part[POOL];
    if (len[EV] != m.n * sizeof(dbk_event_t) || len[EX] != m.ex_n * sizeof(int32_t) ||
        len[RULES] != m.rule_n * sizeof(dbk_rule_t) || len[ZONES] != sizeof(zones_t) ||
        len[POOL] != m.pool_len || (m.pool_len && pool[m.pool_len - 1]) ||
        (uintptr_t)part[EX] % sizeof(int32_t) != 0) {
        return false;
    }
    memcpy(s_zt, part[ZONES], sizeof(zones_t));
    for (uint32_t i = 0; i < m.n; i++) {
        dbk_event_t e;
        memcpy(&e, (const char *)part[EV] + i * sizeof(e), sizeof(e));
        if (e.alarm == DBK_NO_ALARM) {
            continue;
        }
        uintptr_t k = (uintptr_t)e.rule; /* its place in the rules, + 1 */
        if (k > m.rule_n || e.list >= m.pool_len ||
            (uint64_t)e.ex_i + e.ex_n + e.hid_n + e.rd_n > m.ex_n) {
            return false;
        }
        e.rule = NULL;
        if (k) {
            memcpy(&p->rule, (const char *)part[RULES] + (k - 1) * sizeof(dbk_rule_t),
                   sizeof(dbk_rule_t));
            e.rule = &p->rule;
        }
        scan_alarm(p, &e, part[EX], pool + e.list);
    }
    return true;
}

int64_t dbk_scan_next_alarm(int64_t now, char *label, int cap)
{
    static char summary[48], rule[RRULE_MAX], uid[64];
    char *line = s_scan_line;
    static int32_t ex[SCAN_EX];
    static int ex_n;
    static parse_t p;
    label[0] = '\0';
    zones_t *keep_zt = s_zt;
    bool keep_version = s.has_version;
    s_zt = &s_scan_zones;
    memset(s_zt, 0, sizeof(*s_zt));
    s_scan_ov_n = 0;
    int64_t best = -1;
    memset(&p, 0, sizeof(p));
    p.now = now;
    p.best = -1;
    if (scan_index(&p)) {
        best = scan_label(&p, label, cap);
        s_zt = keep_zt;
        return best;
    }
    memset(s_zt, 0, sizeof(*s_zt));
    /* Pass 1 finds the zones and moved dates; pass 2 the alarms. */
    for (int pass = 0; pass < 2; pass++) {
        memset(&p, 0, sizeof(p));
        if (vt_open(&p.r, DBK_FILE, line, SCAN_LINE) < 0) {
            break;
        }
        p.scan = true;
        p.zones_pass = pass == 0;
        p.text[DBK_T_UID] = uid;
        p.text_cap[DBK_T_UID] = sizeof(uid);
        p.text[DBK_T_SUMMARY] = summary;
        p.text_cap[DBK_T_SUMMARY] = sizeof(summary);
        p.text[DBK_T_RRULE] = rule;
        p.text_cap[DBK_T_RRULE] = sizeof(rule);
        ex_n = 0;
        p.ex = ex;
        p.ex_n = &ex_n;
        p.ex_cap = SCAN_EX;
        p.event = pass == 0 ? scan_note_moved : scan_event;
        p.now = now;
        p.best = -1;
        parse_file(&p);
        vt_close(&p.r);
        if (pass == 1) {
            best = scan_label(&p, label, cap);
        }
    }
    s_zt = keep_zt; /* the scan must not disturb a loaded database */
    s.has_version = keep_version;
    return best;
}

void dbk_scan_alarm_sound(char *out, int cap)
{
    vt_reader_t r; /* about 300 bytes, on the stack only while it reads */
    out[0] = '\0';
    if (!s_scan_len || vt_open(&r, DBK_FILE, s_scan_line, SCAN_LINE) < 0) {
        return;
    }
    if (vt_seek(&r, s_scan_off) == 0) {
        while (vt_next(&r) && r.start < s_scan_off + s_scan_len) {
            if (!r.truncated && !r.sealed && !strcmp(r.name, "X-ALMANAC-SOUND")) {
                if (vt_unescape(r.value, out, cap) < 0) {
                    out[0] = '\0';
                }
                break; /* the first alarm's: the one the Date Book reads */
            }
        }
    }
    vt_close(&r);
}

const char *dbk_alarm_sound(void)
{
    return cfg_get_str("datebook.alarm_sound", "");
}

void dbk_set_alarm_sound(const char *spec)
{
    cfg_set_str("datebook.alarm_sound", spec ? spec : "");
    cfg_save();
    dbk_arm_alarm(); /* the armed alarm takes it */
}

static void alarm_fired(void)
{
    dbk_arm_alarm();
}

void dbk_arm_alarm(void)
{
    char label[ALARM_LABEL_MAX], sound[ALERTSND_SPEC];
    int64_t t = dbk_scan_next_alarm(hal_rtc_get(), label, sizeof(label));
    alarm_set(ALARM_DATEBOOK, t, label, t >= 0 ? alarm_fired : NULL);
    if (t >= 0) {
        dbk_scan_alarm_sound(sound, sizeof(sound));
        alarm_set_sound(ALARM_DATEBOOK, sound[0] ? sound : dbk_alarm_sound());
    }
}

/* ---- Beaming --------------------------------------------------------------------------- */

static bool s_keep; /* dbk_db_export_kept: shut events copied as stored */

bool dbk_db_write(int i, struct fs_writer *w)
{
    seal_sync();
    if (i < 0 || i >= s.n || (s.ev[i].shut && !(s_keep && s.ev[i].raw_len))) {
        return false; /* shut: sealed, the key not unlocked (os/seal.h) */
    }
    vt_copy_t c = {.fd = -1};
    if (s.had_file && vt_copy_open(&c, DBK_FILE) < 0) {
        return false;
    }
    s_zt = &s_db_zones;
    vt_put_raw(w, "BEGIN", "VCALENDAR");
    vt_put_raw(w, "VERSION", "2.0");
    vt_put_raw(w, "PRODID", "-//Almanac//Beam//EN");
    const zone_t *z = zone_at(s.ev[i].zone);
    if (z && z->known) {
        write_vtimezone(w, z); /* the receiver may not know this zone */
    }
    /* The event, and the moved dates of its series (same UID). */
    char uid[UID_MAX];
    snprintf(uid, sizeof(uid), "%s", dbk_db_text(i, DBK_T_UID));
    uint32_t h = s.ev[i].uid_hash;
    for (int j = 0; j < s.n; j++) {
        if (j != i && !(uid[0] && uid_is(j, uid, h))) {
            continue;
        }
        const dbk_event_t *e = &s.ev[j];
        if (e->shut && s_keep && e->raw_len) {
            copy_event(w, &c, e); /* sealed values as they are */
            continue;
        }
        if (e->shut) {
            continue;
        }
        /* A private event sealed in the file is written open (the receiver has no key). */
        if (e->raw_len && !(e->flags & DBK_F_DIRTY) && !((e->flags & DBK_F_PRIVATE) && seal_enabled())) {
            copy_event(w, &c, e);
        } else {
            write_event(w, &c, j);
        }
    }
    vt_put_raw(w, "END", "VCALENDAR");
    vt_copy_close(&c);
    return true;
}

int dbk_db_export(int i, char *out, int cap)
{
    fs_writer_t w;
    fs_writer_open_mem(&w, out, cap);
    if (!dbk_db_write(i, &w)) {
        return -1;
    }
    int n = fs_writer_mem_end(&w);
    return n < 0 ? -1 : n;
}

int dbk_db_export_kept(int i, char *out, int cap)
{
    s_keep = true;
    int n = dbk_db_export(i, out, cap);
    s_keep = false;
    return n;
}

/* `line` starts with `what`, ignoring case. */
static bool starts_ci(const char *line, const char *what)
{
    for (; *what; line++, what++) {
        char a = *line, b = *what;
        if (a >= 'a' && a <= 'z') {
            a = (char)(a - 32);
        }
        if (a != b) {
            return false;
        }
    }
    return true;
}

#define IMP_TZ_MAX   4
#define IMP_LINE_MAX 96

typedef struct {
    char tzid[IMP_TZ_MAX][TZID_MAX];
    bool tz_have[IMP_TZ_MAX]; /* the file already has this VTIMEZONE */
    int tz_n;
    char uid[IMP_LINE_MAX];
    bool uid_dup;
    int events;
} import_t;

/* Calls fn for each line of text (without its line break). */
static void each_line(const char *text, int len, void (*fn)(const char *line, int n, void *ctx),
                      void *ctx)
{
    for (const char *p = text, *end = text + len; p < end;) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        int n = (int)((nl ? nl : end) - p);
        fn(p, n && p[n - 1] == '\r' ? n - 1 : n, ctx);
        p = nl ? nl + 1 : end;
    }
}

/* First pass over the beam: its zones (one entry per VTIMEZONE, in order) and the
 * event's UID. */
static int s_imp_depth;
static bool s_imp_in_tz;
static void imp_survey(const char *line, int n, void *ctx)
{
    import_t *im = ctx;
    char l[IMP_LINE_MAX];
    int k = n < IMP_LINE_MAX - 1 ? n : IMP_LINE_MAX - 1;
    memcpy(l, line, (size_t)k);
    l[k] = '\0';
    if (starts_ci(l, "BEGIN:")) {
        s_imp_depth++;
        if (s_imp_depth == 2) {
            im->events += starts_ci(l, "BEGIN:VEVENT");
            s_imp_in_tz = starts_ci(l, "BEGIN:VTIMEZONE");
            if (s_imp_in_tz && im->tz_n < IMP_TZ_MAX) {
                im->tzid[im->tz_n++][0] = '\0';
            }
        }
    } else if (starts_ci(l, "END:")) {
        s_imp_depth--;
    } else if (s_imp_depth == 2 && s_imp_in_tz && starts_ci(l, "TZID:") && im->tz_n > 0) {
        snprintf(im->tzid[im->tz_n - 1], TZID_MAX, "%.*s", TZID_MAX - 1, l + 5);
    } else if (s_imp_depth == 2 && !s_imp_in_tz && starts_ci(l, "UID:") && !im->uid[0]) {
        snprintf(im->uid, sizeof(im->uid), "%s", l + 4);
    }
}

/* Second pass: write the beam's VTIMEZONEs (unless the file has them) and VEVENTs. */
typedef struct {
    import_t *im;
    fs_writer_t *w;
    bool copy; /* inside a component being copied */
    bool is_tz;
    int tz_seen; /* VTIMEZONEs passed: index into im->tzid (same order as the survey) */
    char suffix[24];
} imp_out_t;

static void imp_write(const char *line, int n, void *ctx)
{
    imp_out_t *o = ctx;
    char l[IMP_LINE_MAX];
    int k = n < IMP_LINE_MAX - 1 ? n : IMP_LINE_MAX - 1;
    memcpy(l, line, (size_t)k);
    l[k] = '\0';
    bool begin = starts_ci(l, "BEGIN:"), end = starts_ci(l, "END:");
    if (begin) {
        s_imp_depth++;
        if (s_imp_depth == 2) {
            o->is_tz = starts_ci(l, "BEGIN:VTIMEZONE");
            o->copy = starts_ci(l, "BEGIN:VEVENT");
            if (o->is_tz) { /* left out if the file has this zone already */
                int z = o->tz_seen++;
                o->copy = !(z < o->im->tz_n && o->im->tz_have[z]);
            }
        }
    }
    if (o->copy) {
        if (!o->is_tz && s_imp_depth == 2 && o->im->uid_dup && starts_ci(l, "UID:")) {
            fs_writer_put(o->w, line, n);
            fs_writer_puts(o->w, o->suffix); /* a copy of an event already here */
        } else {
            fs_writer_put(o->w, line, n);
        }
        fs_writer_put(o->w, "\r\n", 2);
    }
    if (end) {
        if (s_imp_depth == 2) {
            o->copy = false;
        }
        s_imp_depth--;
    }
}

int dbk_db_import(const char *text, int len, char *uid_out, int uid_cap)
{
    static import_t im;
    memset(&im, 0, sizeof(im));
    s_imp_depth = 0;
    each_line(text, len, imp_survey, &im);
    if (im.events == 0 || s_imp_depth != 0 || !starts_ci(text, "BEGIN:VCALENDAR")) {
        LOG_W(TAG, "beamed event is not a calendar with an event; refused");
        return HAL_FS_EINVAL;
    }

    /* Survey the file: where its last END:VCALENDAR starts, its zones and UIDs. */
    uint32_t size = 0, end_off = UINT32_MAX, line_off = 0;
    late_settle(DBK_FILE);
    int fd = hal_fs_open(DBK_FILE, HAL_FS_READ);
    bool have_file = fd >= 0;
    if (!have_file && fd != HAL_FS_ENOENT) {
        return fd;
    }
    if (have_file) {
        char chunk[256], l[IMP_LINE_MAX];
        int ll = 0, n, depth = 0;
        bool in_tz = false;
        for (;;) {
            n = hal_fs_read(fd, chunk, sizeof(chunk));
            for (int i = 0; i <= n; i++) {
                bool eof = n <= 0;
                char ch = eof ? '\n' : (i < n ? chunk[i] : 0);
                if (!eof && i == n) {
                    break;
                }
                if (ch == '\n') {
                    l[ll] = '\0';
                    if (starts_ci(l, "BEGIN:")) {
                        depth++;
                        in_tz = depth == 2 && starts_ci(l, "BEGIN:VTIMEZONE");
                    } else if (starts_ci(l, "END:")) {
                        if (depth == 1 && starts_ci(l, "END:VCALENDAR")) {
                            end_off = line_off;
                        }
                        depth--;
                    } else if (depth == 2 && in_tz && starts_ci(l, "TZID:")) {
                        for (int z = 0; z < im.tz_n; z++) {
                            im.tz_have[z] |= !strcmp(im.tzid[z], l + 5);
                        }
                    } else if (depth == 2 && !in_tz && starts_ci(l, "UID:") && im.uid[0]) {
                        im.uid_dup |= !strcmp(im.uid, l + 4);
                    }
                    ll = 0;
                    line_off = size + (uint32_t)i + 1;
                    if (eof) {
                        break;
                    }
                } else if (ch != '\r' && ll < IMP_LINE_MAX - 1) {
                    l[ll++] = ch;
                }
            }
            if (n <= 0) {
                break;
            }
            size += (uint32_t)n;
        }
        hal_fs_close(fd);
        if (n < 0) {
            return n;
        }
        if (end_off == UINT32_MAX) {
            LOG_W(TAG, "%s has no END:VCALENDAR; beamed event refused", DBK_FILE);
            return HAL_FS_EINVAL;
        }
    }

    fs_mkdirs(FS_DATA_DIR);
    vt_copy_t c = {.fd = -1};
    if (have_file && vt_copy_open(&c, DBK_FILE) < 0) {
        return HAL_FS_EIO;
    }
    fs_writer_t w;
    imp_out_t o = {.im = &im, .w = &w};
    snprintf(o.suffix, sizeof(o.suffix), "-beam%lld", (long long)hal_rtc_get());
    if (fs_writer_open(&w, DBK_FILE) == 0) {
        if (have_file) {
            if (end_off) {
                vt_copy(&c, &w, 0, end_off);
            }
        } else {
            vt_put_raw(&w, "BEGIN", "VCALENDAR");
            vt_put_raw(&w, "VERSION", "2.0");
            vt_put_raw(&w, "PRODID", "-//Almanac//Date Book//EN");
        }
        s_imp_depth = 0;
        each_line(text, len, imp_write, &o);
        if (have_file) {
            vt_copy(&c, &w, end_off, size - end_off);
        } else {
            vt_put_raw(&w, "END", "VCALENDAR");
        }
    }
    vt_copy_close(&c);
    dbk_db_close(); /* the file is about to be replaced */
    int rc = fs_writer_commit(&w);
    if (rc == 0 && uid_out) {
        snprintf(uid_out, (size_t)uid_cap, "%s%s", im.uid, im.uid_dup ? o.suffix : "");
    }
    return rc;
}
