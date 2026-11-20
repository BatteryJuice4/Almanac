#include "os/tz.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/dt.h"

/* Rules as of 2026 (IANA tzdata). */
const tz_zone_t tz_zones[] = {
    {"UTC", "UTC", "UTC0"},
    {"Pacific/Pago_Pago", "Pago Pago", "SST11"},
    {"Pacific/Honolulu", "Honolulu", "HST10"},
    {"America/Anchorage", "Anchorage", "AKST9AKDT,M3.2.0,M11.1.0"},
    {"America/Los_Angeles", "Los Angeles", "PST8PDT,M3.2.0,M11.1.0"},
    {"America/Vancouver", "Vancouver", "PST8PDT,M3.2.0,M11.1.0"},
    {"America/Phoenix", "Phoenix", "MST7"},
    {"America/Denver", "Denver", "MST7MDT,M3.2.0,M11.1.0"},
    {"America/Chicago", "Chicago", "CST6CDT,M3.2.0,M11.1.0"},
    {"America/Mexico_City", "Mexico City", "CST6"},
    {"America/New_York", "New York", "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Toronto", "Toronto", "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Bogota", "Bogota", "<-05>5"},
    {"America/Lima", "Lima", "<-05>5"},
    {"America/Halifax", "Halifax", "AST4ADT,M3.2.0,M11.1.0"},
    {"America/Caracas", "Caracas", "<-04>4"},
    {"America/Santiago", "Santiago", "<-04>4<-03>,M9.1.6/24,M4.1.6/24"},
    {"America/St_Johns", "St. John's", "NST3:30NDT,M3.2.0,M11.1.0"},
    {"America/Sao_Paulo", "Sao Paulo", "<-03>3"},
    {"America/Argentina/Buenos_Aires", "Buenos Aires", "<-03>3"},
    {"Atlantic/Azores", "Azores", "<-01>1<+00>,M3.5.0/0,M10.5.0/1"},
    {"Europe/London", "London", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Europe/Dublin", "Dublin", "GMT0IST,M3.5.0/1,M10.5.0"},
    {"Europe/Lisbon", "Lisbon", "WET0WEST,M3.5.0/1,M10.5.0"},
    {"Africa/Lagos", "Lagos", "WAT-1"},
    {"Europe/Paris", "Paris", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Berlin", "Berlin", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Madrid", "Madrid", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Rome", "Rome", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Amsterdam", "Amsterdam", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Stockholm", "Stockholm", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Warsaw", "Warsaw", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Africa/Johannesburg", "Johannesburg", "SAST-2"},
    {"Africa/Cairo", "Cairo", "EET-2EEST,M4.5.5/0,M10.5.4/24"},
    {"Europe/Athens", "Athens", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"Europe/Helsinki", "Helsinki", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"Europe/Kyiv", "Kyiv", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"Asia/Jerusalem", "Jerusalem", "IST-2IDT,M3.4.4/26,M10.5.0"},
    {"Europe/Istanbul", "Istanbul", "<+03>-3"},
    {"Europe/Moscow", "Moscow", "MSK-3"},
    {"Africa/Nairobi", "Nairobi", "EAT-3"},
    {"Asia/Riyadh", "Riyadh", "<+03>-3"},
    {"Asia/Tehran", "Tehran", "<+0330>-3:30"},
    {"Asia/Dubai", "Dubai", "<+04>-4"},
    {"Asia/Karachi", "Karachi", "PKT-5"},
    {"Asia/Kolkata", "India", "IST-5:30"},
    {"Asia/Kathmandu", "Kathmandu", "<+0545>-5:45"},
    {"Asia/Dhaka", "Dhaka", "<+06>-6"},
    {"Asia/Bangkok", "Bangkok", "<+07>-7"},
    {"Asia/Jakarta", "Jakarta", "WIB-7"},
    {"Asia/Shanghai", "China", "CST-8"},
    {"Asia/Hong_Kong", "Hong Kong", "HKT-8"},
    {"Asia/Singapore", "Singapore", "<+08>-8"},
    {"Asia/Manila", "Manila", "PST-8"},
    {"Australia/Perth", "Perth", "AWST-8"},
    {"Asia/Tokyo", "Tokyo", "JST-9"},
    {"Asia/Seoul", "Seoul", "KST-9"},
    {"Australia/Darwin", "Darwin", "ACST-9:30"},
    {"Australia/Adelaide", "Adelaide", "ACST-9:30ACDT,M10.1.0,M4.1.0/3"},
    {"Australia/Brisbane", "Brisbane", "AEST-10"},
    {"Australia/Sydney", "Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"Australia/Melbourne", "Melbourne", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"Pacific/Noumea", "Noumea", "<+11>-11"},
    {"Pacific/Auckland", "Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
    {"Pacific/Fiji", "Fiji", "<+12>-12"},
    {"Pacific/Tongatapu", "Tonga", "<+13>-13"},
    {"Pacific/Kiritimati", "Kiritimati", "<+14>-14"},
};
const int tz_zone_count = (int)(sizeof(tz_zones) / sizeof(tz_zones[0]));

static const struct {
    const char *alias, *id;
} s_alias[] = {
    {"Etc/UTC", "UTC"},
    {"Etc/GMT", "UTC"},
    {"GMT", "UTC"},
    {"Z", "UTC"},
    {"US/Eastern", "America/New_York"},
    {"US/Central", "America/Chicago"},
    {"US/Mountain", "America/Denver"},
    {"US/Pacific", "America/Los_Angeles"},
    {"US/Arizona", "America/Phoenix"},
    {"US/Alaska", "America/Anchorage"},
    {"US/Hawaii", "Pacific/Honolulu"},
    {"Asia/Calcutta", "Asia/Kolkata"},
    {"Europe/Kiev", "Europe/Kyiv"},
    {"Australia/ACT", "Australia/Sydney"},
    {"Asia/Katmandu", "Asia/Kathmandu"},
    {"Europe/Brussels", "Europe/Paris"},
    {"Europe/Vienna", "Europe/Berlin"},
    {"Europe/Zurich", "Europe/Berlin"},
    {"Europe/Prague", "Europe/Berlin"},
    {"Europe/Copenhagen", "Europe/Berlin"},
    {"Europe/Oslo", "Europe/Berlin"},
    {"Europe/Budapest", "Europe/Berlin"},
    {"Asia/Taipei", "Asia/Shanghai"},
    {"Asia/Kuala_Lumpur", "Asia/Singapore"},
};

int tz_find(const char *id)
{
    if (!id || !*id) {
        return -1;
    }
    for (int i = 0; i < tz_zone_count; i++) {
        if (!strcmp(tz_zones[i].id, id)) {
            return i;
        }
    }
    for (size_t i = 0; i < sizeof(s_alias) / sizeof(s_alias[0]); i++) {
        if (!strcmp(s_alias[i].alias, id)) {
            return tz_find(s_alias[i].id);
        }
    }
    return -1;
}

/* ---- POSIX rules ----------------------------------------------------------------------- */

static bool skip_name(const char **p)
{
    const char *s = *p;
    if (*s == '<') {
        const char *e = strchr(s, '>');
        if (!e || e - s < 2) {
            return false;
        }
        *p = e + 1;
        return true;
    }
    int n = 0;
    while ((s[n] >= 'A' && s[n] <= 'Z') || (s[n] >= 'a' && s[n] <= 'z')) {
        n++;
    }
    if (n < 3) {
        return false;
    }
    *p = s + n;
    return true;
}

/* [+-]hh[:mm[:ss]] -> minutes. Allows up to 167 hours (rule times). */
static bool parse_hms(const char **p, int *minutes)
{
    const char *s = *p;
    int sign = 1;
    if (*s == '+' || *s == '-') {
        sign = *s == '-' ? -1 : 1;
        s++;
    }
    if (*s < '0' || *s > '9') {
        return false;
    }
    int h = 0, m = 0, sec = 0;
    while (*s >= '0' && *s <= '9') {
        h = h * 10 + (*s++ - '0');
        if (h > 167) {
            return false;
        }
    }
    if (*s == ':') {
        s++;
        if (s[0] < '0' || s[0] > '5' || s[1] < '0' || s[1] > '9') {
            return false;
        }
        m = (s[0] - '0') * 10 + (s[1] - '0');
        s += 2;
        if (*s == ':') {
            s++;
            if (s[0] < '0' || s[0] > '5' || s[1] < '0' || s[1] > '9') {
                return false;
            }
            sec = (s[0] - '0') * 10 + (s[1] - '0');
            s += 2;
        }
    }
    *minutes = sign * (h * 60 + m + sec / 60);
    *p = s;
    return true;
}

static bool parse_num(const char **p, int lo, int hi, int *v)
{
    const char *s = *p;
    int n = 0, d = 0;
    while (*s >= '0' && *s <= '9' && d < 3) {
        n = n * 10 + (*s++ - '0');
        d++;
    }
    if (!d || n < lo || n > hi) {
        return false;
    }
    *v = n;
    *p = s;
    return true;
}

/* ",Mm.w.d[/time]" */
static bool parse_change(const char **p, tz_change_t *c)
{
    const char *s = *p;
    int m, w, d;
    if (*s++ != ',' || *s++ != 'M' || !parse_num(&s, 1, 12, &m) || *s++ != '.' ||
        !parse_num(&s, 1, 5, &w) || *s++ != '.' || !parse_num(&s, 0, 6, &d)) {
        return false;
    }
    int t = 120;
    if (*s == '/') {
        s++;
        if (!parse_hms(&s, &t)) {
            return false;
        }
    }
    c->month = (int8_t)m;
    c->week = (int8_t)w;
    c->wday = (int8_t)d;
    c->after = 0;
    c->minute = (int16_t)t;
    *p = s;
    return true;
}

bool tz_parse_posix(const char *s, tz_rule_t *r)
{
    memset(r, 0, sizeof(*r));
    int off;
    if (!s || !skip_name(&s) || !parse_hms(&s, &off) || off < -24 * 60 || off > 24 * 60) {
        return false;
    }
    r->std = (int16_t)-off;
    if (!*s) {
        r->dst = r->std;
        return true;
    }
    if (!skip_name(&s)) {
        return false;
    }
    int doff = off - 60;
    if (*s && *s != ',') {
        if (!parse_hms(&s, &doff) || doff < -24 * 60 || doff > 24 * 60) {
            return false;
        }
    }
    r->dst = (int16_t)-doff;
    r->has_dst = true;
    if (!*s) {
        /* No dates given: the US rule, as POSIX suggests. */
        r->to_dst = (tz_change_t){3, 2, 0, 0, 120};
        r->to_std = (tz_change_t){11, 1, 0, 0, 120};
        return true;
    }
    return parse_change(&s, &r->to_dst) && parse_change(&s, &r->to_std) && !*s;
}

static int fmt_off(char *out, int cap, int east)
{
    int west = -east;
    const char *sign = west < 0 ? "-" : "";
    int a = west < 0 ? -west : west;
    if (a % 60) {
        return snprintf(out, (size_t)cap, "%s%d:%02d", sign, a / 60, a % 60);
    }
    return snprintf(out, (size_t)cap, "%s%d", sign, a / 60);
}

void tz_format_posix(const tz_rule_t *r, char *out, int cap)
{
    int n = snprintf(out, (size_t)cap, "STD");
    n += fmt_off(out + n, cap - n, r->std);
    if (!r->has_dst || n >= cap) {
        return;
    }
    n += snprintf(out + n, (size_t)(cap - n), "DST");
    n += fmt_off(out + n, cap - n, r->dst);
    const tz_change_t *c[2] = {&r->to_dst, &r->to_std};
    for (int i = 0; i < 2 && n < cap; i++) {
        n += snprintf(out + n, (size_t)(cap - n), ",M%d.%d.%d/", c[i]->month, c[i]->week,
                      c[i]->wday);
        int t = c[i]->minute;
        if (n < cap) {
            n += fmt_off(out + n, cap - n, -t);
        }
    }
}

/* Local time (seconds) of a change in year y. */
static int64_t change_time(const tz_change_t *c, int y)
{
    int dim = dt_days_in_month(y, c->month);
    int d;
    if (c->after > 0) {
        d = c->after + (c->wday - dt_weekday(y, c->month, c->after > dim ? dim : c->after) + 7) % 7;
    } else {
        int first = 1 + (c->wday - dt_weekday(y, c->month, 1) + 7) % 7;
        d = first + 7 * (c->week - 1);
        while (d > dim) {
            d -= 7;
        }
    }
    return (int64_t)dt_days_from_civil(y, c->month, d) * 86400 + (int64_t)c->minute * 60;
}

int tz_offset(const tz_rule_t *r, int64_t utc)
{
    if (!r->has_dst) {
        return r->std;
    }
    dt_t t;
    dt_from_secs(utc + (int64_t)r->std * 60, &t);
    int64_t on = change_time(&r->to_dst, t.year) - (int64_t)r->std * 60;
    int64_t off = change_time(&r->to_std, t.year) - (int64_t)r->dst * 60;
    bool dst = on < off ? (utc >= on && utc < off) : !(utc >= off && utc < on);
    return dst ? r->dst : r->std;
}

int64_t tz_rule_local(const tz_rule_t *r, int64_t utc)
{
    return utc + (int64_t)tz_offset(r, utc) * 60;
}

int64_t tz_rule_utc(const tz_rule_t *r, int64_t local)
{
    if (!r->has_dst) {
        return local - (int64_t)r->std * 60;
    }
    int64_t u = local - (int64_t)r->dst * 60;
    if (tz_offset(r, u) == r->dst) {
        return u;
    }
    return local - (int64_t)r->std * 60; /* standard time, or the skipped hour */
}

void tz_format_offset(int minutes, char *out, int cap)
{
    int a = minutes < 0 ? -minutes : minutes;
    if (a == 0) {
        snprintf(out, (size_t)cap, "UTC");
    } else if (a % 60) {
        snprintf(out, (size_t)cap, "UTC%c%d:%02d", minutes < 0 ? '-' : '+', a / 60, a % 60);
    } else {
        snprintf(out, (size_t)cap, "UTC%c%d", minutes < 0 ? '-' : '+', a / 60);
    }
}

/* ---- Device zone ----------------------------------------------------------------------- */

static int s_index;
static bool s_chosen;
static tz_rule_t s_rule;

static void apply(int index)
{
    s_index = index;
    if (!tz_parse_posix(tz_zones[index].posix, &s_rule)) {
        memset(&s_rule, 0, sizeof(s_rule));
    }
}

void tz_init(void)
{
    const char *id = cfg_get_str("clock.tz", "");
    int i = tz_find(id);
    s_chosen = i >= 0;
    apply(i >= 0 ? i : 0);
}

int tz_device_index(void)
{
    return s_index;
}

bool tz_device_chosen(void)
{
    return s_chosen;
}

void tz_set_device(int index)
{
    if (index < 0 || index >= tz_zone_count) {
        return;
    }
    apply(index);
    s_chosen = true;
    cfg_set_str("clock.tz", tz_zones[index].id);
    cfg_save();
}

const tz_rule_t *tz_device(void)
{
    return &s_rule;
}

int64_t tz_local(int64_t utc)
{
    return tz_rule_local(&s_rule, utc);
}

int64_t tz_utc(int64_t local)
{
    return tz_rule_utc(&s_rule, local);
}

int64_t tz_now(void)
{
    return tz_local(hal_rtc_get());
}
