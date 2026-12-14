#include "apps/datebook/dbk_rule.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os/tr.h"
#include "os/dt.h"

#define NO_DAY INT32_MIN

typedef struct {
    int y, m, d, wd, yday, dim, diy;
} dinfo_t;

static int32_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    return (int32_t)((a % b != 0 && (a < 0) != (b < 0)) ? q - 1 : q);
}

static int weekday_of(int32_t day)
{
    return (int)(((day % 7) + 7 + 4) % 7); /* 1970-01-01 was a Thursday */
}

static void info(int32_t day, dinfo_t *i)
{
    dt_civil_from_days(day, &i->y, &i->m, &i->d);
    i->wd = weekday_of(day);
    i->yday = (int)(day - dt_days_from_civil(i->y, 1, 1)) + 1;
    i->dim = dt_days_in_month(i->y, i->m);
    i->diy = dt_is_leap(i->y) ? 366 : 365;
}

static int32_t week_start(int32_t day, int wkst)
{
    return day - (weekday_of(day) - wkst + 7) % 7;
}

/* Start of week 1: the first week with at least 4 days in the year. */
static int32_t week1_start(int y, int wkst)
{
    int32_t j1 = dt_days_from_civil(y, 1, 1);
    int32_t ws = week_start(j1, wkst);
    return j1 - ws > 3 ? ws + 7 : ws;
}

static void week_number(int32_t day, int y, int wkst, int *wn, int *nweeks)
{
    int32_t w1 = week1_start(y, wkst), next = week1_start(y + 1, wkst);
    if (day < w1) {
        next = w1;
        w1 = week1_start(y - 1, wkst);
    } else if (day >= next) {
        w1 = next;
        next = week1_start(y + 2, wkst);
    }
    *wn = (int)((day - w1) / 7) + 1;
    *nweeks = (int)((next - w1) / 7);
}

/* ---- Parsing --------------------------------------------------------------------------- */

static const char *const s_wd_code[7] = {"SU", "MO", "TU", "WE", "TH", "FR", "SA"};

static int wd_code(const char *c)
{
    for (int i = 0; i < 7; i++) {
        if (c[0] == s_wd_code[i][0] && c[1] == s_wd_code[i][1]) {
            return i;
        }
    }
    return -1;
}

/* Integer with optional sign, whole token. */
static bool int_tok(const char *s, long lo, long hi, long *v)
{
    char *end;
    long n = strtol(s, &end, 10);
    if (end == s || *end || n < lo || n > hi) {
        return false;
    }
    *v = n;
    return true;
}

/* Calls item() for each comma-separated item of `list` (modified in place). */
static bool each_item(char *list, bool (*item)(dbk_rule_t *, const char *), dbk_rule_t *r)
{
    char *save = NULL;
    bool any = false;
    for (char *t = strtok_r(list, ",", &save); t; t = strtok_r(NULL, ",", &save)) {
        if (!item(r, t)) {
            return false;
        }
        any = true;
    }
    return any;
}

static bool item_day(dbk_rule_t *r, const char *t)
{
    long n = 0;
    size_t len = strlen(t);
    if (len < 2) {
        return false;
    }
    int wd = wd_code(t + len - 2);
    if (wd < 0) {
        return false;
    }
    if (len > 2) {
        char num[8];
        if (len - 2 >= sizeof(num)) {
            return false;
        }
        memcpy(num, t, len - 2);
        num[len - 2] = '\0';
        if (!int_tok(num, -53, 53, &n) || n == 0) {
            return false;
        }
    }
    if (n == 0) {
        r->wdays |= (uint8_t)(1u << wd);
        return true;
    }
    if (r->n_nth >= DBK_RULE_LIST) {
        return false;
    }
    r->nth[r->n_nth].n = (int8_t)n;
    r->nth[r->n_nth].wd = (uint8_t)wd;
    r->n_nth++;
    return true;
}

static bool item_mday(dbk_rule_t *r, const char *t)
{
    long n;
    if (!int_tok(t, -31, 31, &n) || n == 0) {
        return false;
    }
    if (n > 0) {
        r->mday_pos |= 1u << n;
    } else {
        r->mday_neg |= 1u << -n;
    }
    return true;
}

static bool item_month(dbk_rule_t *r, const char *t)
{
    long n;
    if (!int_tok(t, 1, 12, &n)) {
        return false;
    }
    r->bymonth |= (uint16_t)(1u << n);
    return true;
}

static bool item_yday(dbk_rule_t *r, const char *t)
{
    long n;
    if (!int_tok(t, -366, 366, &n) || n == 0 || r->n_yd >= DBK_RULE_LIST) {
        return false;
    }
    r->yd[r->n_yd++] = (int16_t)n;
    return true;
}

static bool item_week(dbk_rule_t *r, const char *t)
{
    long n;
    if (!int_tok(t, -53, 53, &n) || n == 0 || r->n_wn >= DBK_RULE_LIST) {
        return false;
    }
    r->wn[r->n_wn++] = (int8_t)n;
    return true;
}

static bool item_setpos(dbk_rule_t *r, const char *t)
{
    long n;
    if (!int_tok(t, -366, 366, &n) || n == 0 || r->n_sp >= DBK_RULE_LIST) {
        return false;
    }
    r->sp[r->n_sp++] = (int16_t)n;
    return true;
}

static bool item_time(dbk_rule_t *r, const char *t)
{
    long n;
    (void)r;
    return int_tok(t, 0, 60, &n); /* BYHOUR/BYMINUTE/BYSECOND: checked, not used */
}

bool dbk_rule_parse(const char *rrule, dbk_rule_t *r, char *until, int until_cap)
{
    static const char *const freqs[] = {"SECONDLY", "MINUTELY", "HOURLY", "DAILY",
                                        "WEEKLY",   "MONTHLY",  "YEARLY"};
    char buf[256];
    memset(r, 0, sizeof(*r));
    r->interval = 1;
    r->wkst = 1;
    if (until_cap > 0) {
        until[0] = '\0';
    }
    if (strlen(rrule) >= sizeof(buf)) {
        return false;
    }
    for (size_t i = 0;; i++) {
        char c = rrule[i];
        buf[i] = (char)(c >= 'a' && c <= 'z' ? c - 32 : c);
        if (!c) {
            break;
        }
    }
    int freq = -1;
    bool has_until = false;
    char *save = NULL;
    for (char *tok = strtok_r(buf, ";", &save); tok; tok = strtok_r(NULL, ";", &save)) {
        char *v = strchr(tok, '=');
        if (!v) {
            return false;
        }
        *v++ = '\0';
        long n = 0;
        bool ok = true;
        if (!strcmp(tok, "FREQ")) {
            for (int i = 0; i < 7; i++) {
                if (!strcmp(v, freqs[i])) {
                    freq = i;
                }
            }
            ok = freq >= 0;
        } else if (!strcmp(tok, "INTERVAL")) {
            ok = int_tok(v, 1, 65535, &n);
            r->interval = (uint16_t)n;
        } else if (!strcmp(tok, "COUNT")) {
            ok = !has_until && int_tok(v, 1, 1000000, &n);
            r->count = (int32_t)n;
        } else if (!strcmp(tok, "UNTIL")) {
            ok = !r->count && (int)strlen(v) < until_cap;
            if (ok) {
                snprintf(until, (size_t)until_cap, "%s", v);
                has_until = true;
            }
        } else if (!strcmp(tok, "WKST")) {
            int wd = strlen(v) == 2 ? wd_code(v) : -1;
            ok = wd >= 0;
            r->wkst = (uint8_t)wd;
        } else if (!strcmp(tok, "BYDAY")) {
            ok = each_item(v, item_day, r);
        } else if (!strcmp(tok, "BYMONTHDAY")) {
            ok = each_item(v, item_mday, r);
        } else if (!strcmp(tok, "BYMONTH")) {
            ok = each_item(v, item_month, r);
        } else if (!strcmp(tok, "BYYEARDAY")) {
            ok = each_item(v, item_yday, r);
        } else if (!strcmp(tok, "BYWEEKNO")) {
            ok = each_item(v, item_week, r);
        } else if (!strcmp(tok, "BYSETPOS")) {
            ok = each_item(v, item_setpos, r);
        } else if (!strcmp(tok, "BYHOUR") || !strcmp(tok, "BYMINUTE") || !strcmp(tok, "BYSECOND")) {
            ok = each_item(v, item_time, r);
        } else {
            ok = false; /* RSCALE, SKIP or unknown: leave the rule alone */
        }
        if (!ok) {
            return false;
        }
    }
    if (freq < 0) {
        return false;
    }
    r->freq = (uint8_t)freq;
    /* BYWEEKNO only with YEARLY; ordinals in BYDAY only with MONTHLY/YEARLY (RFC 5545). */
    if (r->n_wn && r->freq != DBK_R_YEARLY) {
        return false;
    }
    return true;
}

/* ---- Matching -------------------------------------------------------------------------- */

static bool none_given(const dbk_rule_t *r)
{
    return !r->n_wn && !r->n_yd && !r->mday_pos && !r->mday_neg && !r->wdays && !r->n_nth;
}

static uint16_t eff_bymonth(const dbk_rule_t *r, const dinfo_t *s)
{
    if (r->freq == DBK_R_YEARLY && !r->bymonth && none_given(r)) {
        return (uint16_t)(1u << s->m);
    }
    return r->bymonth;
}

static bool match(const dbk_rule_t *r, const dinfo_t *s, const dinfo_t *t, int32_t day)
{
    uint32_t mpos = r->mday_pos, mneg = r->mday_neg;
    uint8_t wdays = r->wdays;
    if (none_given(r)) {
        /* Missing parts come from DTSTART. */
        if (r->freq == DBK_R_YEARLY || r->freq == DBK_R_MONTHLY) {
            mpos = 1u << s->d;
        } else if (r->freq == DBK_R_WEEKLY) {
            wdays = (uint8_t)(1u << s->wd);
        }
    }
    uint16_t months = eff_bymonth(r, s);
    if (months && !(months >> t->m & 1)) {
        return false;
    }
    if ((mpos || mneg) && !(mpos >> t->d & 1) && !(mneg >> (t->dim - t->d + 1) & 1)) {
        return false;
    }
    if (r->n_yd) {
        bool ok = false;
        for (int i = 0; i < r->n_yd && !ok; i++) {
            int v = r->yd[i];
            ok = v > 0 ? v == t->yday : t->diy + v + 1 == t->yday;
        }
        if (!ok) {
            return false;
        }
    }
    if (r->n_wn) {
        int wn, nweeks;
        week_number(day, t->y, r->wkst, &wn, &nweeks);
        bool ok = false;
        for (int i = 0; i < r->n_wn && !ok; i++) {
            int v = r->wn[i];
            ok = v > 0 ? v == wn : nweeks + v + 1 == wn;
        }
        if (!ok) {
            return false;
        }
    }
    if (wdays || r->n_nth) {
        bool ok = wdays >> t->wd & 1;
        bool in_month = r->freq == DBK_R_MONTHLY || (r->freq == DBK_R_YEARLY && r->bymonth);
        bool in_year = r->freq == DBK_R_YEARLY && !r->bymonth;
        for (int i = 0; i < r->n_nth && !ok; i++) {
            if (r->nth[i].wd != t->wd) {
                continue;
            }
            int n = r->nth[i].n, pos, neg;
            if (in_month) {
                pos = (t->d - 1) / 7 + 1;
                neg = (t->dim - t->d) / 7 + 1;
            } else if (in_year) {
                pos = (t->yday - 1) / 7 + 1;
                neg = (t->diy - t->yday) / 7 + 1;
            } else {
                ok = true; /* ordinals mean nothing for daily/weekly rules */
                break;
            }
            ok = n > 0 ? pos == n : neg == -n;
        }
        if (!ok) {
            return false;
        }
    }
    return true;
}

static int64_t period_index(const dbk_rule_t *r, int32_t day, const dinfo_t *t)
{
    switch (r->freq) {
    case DBK_R_YEARLY:
        return t->y;
    case DBK_R_MONTHLY:
        return (int64_t)t->y * 12 + t->m - 1;
    case DBK_R_WEEKLY:
        return floor_div(week_start(day, r->wkst), 7);
    default:
        return day;
    }
}

/* First and last day of the period holding `day`. */
static void period_range(const dbk_rule_t *r, int32_t day, const dinfo_t *t, int32_t *a, int32_t *b)
{
    switch (r->freq) {
    case DBK_R_YEARLY:
        *a = dt_days_from_civil(t->y, 1, 1);
        *b = *a + t->diy - 1;
        break;
    case DBK_R_MONTHLY:
        *a = dt_days_from_civil(t->y, t->m, 1);
        *b = *a + t->dim - 1;
        break;
    case DBK_R_WEEKLY:
        *a = week_start(day, r->wkst);
        *b = *a + 6;
        break;
    default:
        *a = *b = day;
        break;
    }
}

static bool subdaily_hit(const dbk_rule_t *r, int32_t start, int start_min, int32_t day)
{
    static const int32_t unit[] = {1, 60, 3600};
    int64_t step = (int64_t)r->interval * unit[r->freq];
    int64_t t0 = start_min < 0 ? 0 : (int64_t)start_min * 60;
    int64_t n = day - start;
    int64_t lo = n * 86400 - t0;
    int64_t k = lo <= 0 ? 0 : (lo + step - 1) / step;
    return t0 + k * step < (n + 1) * 86400;
}

static bool on_day(const dbk_rule_t *r, const dinfo_t *s, int32_t start, int start_min, int32_t day)
{
    if (day < start) {
        return false;
    }
    dinfo_t t;
    info(day, &t);
    if (r->freq < DBK_R_DAILY) {
        return subdaily_hit(r, start, start_min, day) && match(r, s, &t, day);
    }
    if ((period_index(r, day, &t) - period_index(r, start, s)) % r->interval != 0) {
        return false;
    }
    if (!match(r, s, &t, day)) {
        return false;
    }
    if (!r->n_sp) {
        return true;
    }
    int32_t a, b;
    period_range(r, day, &t, &a, &b);
    int total = 0, idx = -1;
    for (int32_t d = a; d <= b; d++) {
        dinfo_t u;
        info(d, &u);
        if (match(r, s, &u, d)) {
            if (d == day) {
                idx = total;
            }
            total++;
        }
    }
    for (int i = 0; i < r->n_sp; i++) {
        int v = r->sp[i];
        if ((v > 0 && idx == v - 1) || (v < 0 && idx == total + v)) {
            return true;
        }
    }
    return false;
}

bool dbk_rule_on(const dbk_rule_t *r, int32_t start, int start_min, int32_t day)
{
    dinfo_t s;
    info(start, &s);
    return on_day(r, &s, start, start_min, day);
}

int32_t dbk_rule_next(const dbk_rule_t *r, int32_t start, int start_min, int32_t from, int32_t last)
{
    dinfo_t s;
    info(start, &s);
    int32_t d = from < start ? start : from;
    uint16_t months = eff_bymonth(r, &s);
    while (d <= last) {
        dinfo_t t;
        info(d, &t);
        if (r->freq >= DBK_R_DAILY) {
            int64_t off = period_index(r, d, &t) - period_index(r, start, &s);
            int64_t skip = off % r->interval;
            if (skip) {
                /* Jump to the next period the INTERVAL allows. */
                int64_t k = r->interval - skip;
                if ((r->freq == DBK_R_YEARLY && t.y + k > 9999) ||
                    (r->freq == DBK_R_MONTHLY && t.y + k / 12 > 9999)) {
                    return NO_DAY;
                }
                switch (r->freq) {
                case DBK_R_YEARLY:
                    d = dt_days_from_civil((int)(t.y + k), 1, 1);
                    break;
                case DBK_R_MONTHLY: {
                    int64_t mi = (int64_t)t.y * 12 + (t.m - 1) + k;
                    d = dt_days_from_civil((int)(mi / 12), (int)(mi % 12) + 1, 1);
                    break;
                }
                case DBK_R_WEEKLY:
                    d = week_start(d, r->wkst) + (int32_t)(7 * k);
                    break;
                default:
                    d += (int32_t)k;
                    break;
                }
                continue;
            }
        }
        if (months && !(months >> t.m & 1)) {
            d += t.dim - t.d + 1; /* next month */
            continue;
        }
        if (on_day(r, &s, start, start_min, d)) {
            return d;
        }
        d++;
    }
    return NO_DAY;
}

void dbk_rule_describe(const dbk_rule_t *r, char *out, int cap)
{
    static const char *const unit[] = {"second", "minute", "hour", "day", "week", "month", "year"};
    static const char *const once[] = {"Every second", "Every minute", "Hourly", "Daily",
                                       "Weekly",       "Monthly",      "Yearly"};
    if (r->interval > 1) {
        snprintf(out, (size_t)cap, "Every %d %ss (custom)", r->interval, unit[r->freq]);
    } else {
        snprintf(out, (size_t)cap, tr("%s (custom)"), tr(once[r->freq]));
    }
}
