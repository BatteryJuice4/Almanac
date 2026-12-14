/* bday.c — see bday.h. */
#include "apps/address/bday.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/address/addr_db.h"
#include "hal.h"
#include "os/dt.h"
#include "os/tr.h"
#include "os/os.h"

static int digits(const char *s, int n)
{
    int v = 0;
    for (int i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') {
            return -1;
        }
        v = v * 10 + (s[i] - '0');
    }
    return v;
}

static bool valid(int y, int m, int d)
{
    return m >= 1 && m <= 12 && d >= 1 && d <= dt_days_in_month(y ? y : 2000, m) &&
           (y == 0 || (y >= 1600 && y <= 2199));
}

bool bday_parse(const char *s, int *y, int *m, int *d)
{
    if (s[0] == '-' && s[1] == '-') {
        *y = 0;
        s += 2;
    } else {
        *y = digits(s, 4);
        if (*y <= 0) {
            return false;
        }
        s += 4;
        s += *s == '-';
    }
    *m = digits(s, 2);
    if (*m < 1) {
        return false;
    }
    s += 2;
    s += *s == '-';
    *d = digits(s, 2);
    return *d >= 1 && (!s[2] || s[2] == 'T') && valid(*y, *m, *d);
}

bool bday_typed(const char *s, int year, int *y, int *m, int *d)
{
    while (*s == ' ') {
        s++;
    }
    int n[3] = {0, 0, 0}, len[3] = {0, 0, 0}, k = 0;
    const char *p = s;
    for (; *p; p++) {
        if (*p >= '0' && *p <= '9') {
            n[k] = n[k] * 10 + (*p - '0');
            if (++len[k] > 4) {
                return false;
            }
        } else if (*p == '/' && k < 2 && len[k]) {
            k++;
        } else {
            break;
        }
    }
    while (*p == ' ') {
        p++;
    }
    if (*p || k == 0 || !len[k]) {
        return bday_parse(s, y, m, d);
    }
    *m = n[0];
    *d = n[1];
    *y = n[2];
    if (k == 2 && len[2] == 2) {
        *y += year / 100 * 100;
        *y -= *y > year ? 100 : 0;
    } else if (k == 2 && len[2] != 4) {
        return false;
    }
    return (k < 2 || *y) && valid(*y, *m, *d);
}

void bday_format(int y, int m, int d, char *out, int cap)
{
    if (y) {
        snprintf(out, (size_t)cap, "%04d-%02d-%02d", y, m, d);
    } else {
        snprintf(out, (size_t)cap, "--%02d-%02d", m, d);
    }
}

void bday_show(const char *bday, char *out, int cap)
{
    int y, m, d;
    if (!bday_parse(bday, &y, &m, &d)) {
        snprintf(out, (size_t)cap, "%s", bday);
    } else if (y) {
        snprintf(out, (size_t)cap, "%d/%d/%d", m, d, y);
    } else {
        snprintf(out, (size_t)cap, "%d/%d", m, d);
    }
}

static int by_date(const void *a, const void *b)
{
    const bday_t *x = a, *y = b;
    int c = (x->m - y->m) * 32 + x->d - y->d;
    return c ? c : strcmp(x->name, y->name);
}

int bday_load(const bday_t **list)
{
    *list = NULL;
    size_t mark = os_app_heap_mark();
    bday_t *b = os_app_alloc_raw(BDAY_MAX * sizeof(bday_t));
    int n = 0;
    if (b && addr_db_init() && addr_db_load() > 0) {
        for (int i = 0; i < addr_db_count() && n < BDAY_MAX; i++) {
            int y, m, d;
            if (!bday_parse(addr_db_bday(i), &y, &m, &d)) {
                continue;
            }
            const char *first = addr_db_field(i, ADDR_FIRST), *last = addr_db_field(i, ADDR_LAST);
            if (!*first && !*last) {
                last = addr_db_field(i, ADDR_COMPANY);
            }
            b[n] = (bday_t){.rec = i, .y = (int16_t)y, .m = (int8_t)m, .d = (int8_t)d,
                            .priv = addr_db_private(i)};
            snprintf(b[n].name, sizeof(b[n].name), "%s%s%s", first, *first && *last ? " " : "", last);
            n++;
        }
        qsort(b, (size_t)n, sizeof(*b), by_date);
    }
    addr_db_close();
    os_app_heap_release(mark);
    /* the same place again, only as big as needed: the list lies there already */
    *list = n ? os_app_alloc_raw((size_t)n * sizeof(bday_t)) : NULL;
    return *list ? n : 0;
}

int bday_on(const bday_t *list, int n, int32_t day, int from)
{
    int y, m, d;
    dt_civil_from_days(day, &y, &m, &d);
    bool leap_too = m == 2 && d == 28 && !dt_is_leap(y);
    for (int i = from; i < n; i++) {
        if (list[i].m == m && (list[i].d == d || (leap_too && list[i].d == 29)) && list[i].y <= y) {
            return i;
        }
    }
    return -1;
}

void bday_title(const bday_t *b, int32_t day, char *out, int cap)
{
    int y, m, d;
    dt_civil_from_days(day, &y, &m, &d);
    if (b->y && y > b->y) {
        snprintf(out, (size_t)cap, tr("%s turns %d"), b->name, y - b->y);
    } else {
        snprintf(out, (size_t)cap, tr("%s's birthday"), b->name);
    }
}
