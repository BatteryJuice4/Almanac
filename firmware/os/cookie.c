/*
 * cookie.c — a card app's cookie jar (cookie.h).
 */
#include "os/cookie.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "os/http.h"

void cookie_clear(cookie_jar_t *j)
{
    j->changed = j->changed || j->n > 0;
    j->n = 0;
}

static const char *skip_ws(const char *s)
{
    while (*s == ' ' || *s == '\t') {
        s++;
    }
    return s;
}

/* Copies s[0..n) without the spaces around it into out (cap bytes). False if too long. */
static bool trim_copy(const char *s, int n, char *out, int cap)
{
    while (n > 0 && (*s == ' ' || *s == '\t')) {
        s++;
        n--;
    }
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) {
        n--;
    }
    if (n >= cap) {
        return false;
    }
    memcpy(out, s, (size_t)n);
    out[n] = '\0';
    return true;
}

static bool domain_match(const char *host, const char *domain)
{
    size_t hn = strlen(host), dn = strlen(domain);
    if (hn == dn) {
        return strcasecmp(host, domain) == 0;
    }
    return hn > dn && host[hn - dn - 1] == '.' && strcasecmp(host + hn - dn, domain) == 0;
}

static bool path_match(const char *req, int req_n, const char *cp)
{
    int cn = (int)strlen(cp);
    if (cn > req_n || strncmp(req, cp, (size_t)cn) != 0) {
        return false;
    }
    return cn == req_n || cp[cn - 1] == '/' || req[cn] == '/';
}

/* Expires: IMF-fixdate, or the old "Wed, 09-Jun-2027 10:18:14 GMT". */
static int64_t parse_expires(const char *v)
{
    char d[48];
    snprintf(d, sizeof(d), "%s", v);
    for (char *c = d; *c; c++) {
        if (*c == '-') {
            *c = ' ';
        }
    }
    int64_t t = http_parse_date(d);
    return t == 0 && strstr(d, " 1970 ") ? 1 : t; /* the epoch itself: long gone */
}

static void drop(cookie_jar_t *j, int i)
{
    memmove(&j->c[i], &j->c[i + 1], (size_t)(j->n - i - 1) * sizeof(cookie_t));
    j->n--;
}

/* Adds or replaces c (same name, domain and path); an expired one removes it. */
static void put(cookie_jar_t *j, const cookie_t *c, int64_t now)
{
    for (int i = 0; i < j->n; i++) {
        cookie_t *o = &j->c[i];
        if (!strcmp(o->name, c->name) && !strcasecmp(o->domain, c->domain) &&
            !strcmp(o->path, c->path)) {
            j->changed = j->changed || o->expires || c->expires;
            drop(j, i);
            break;
        }
    }
    if (c->expires && c->expires <= now) {
        return; /* a deletion */
    }
    if (j->n == COOKIE_MAX) {
        j->changed = j->changed || j->c[0].expires;
        drop(j, 0);
    }
    j->c[j->n++] = *c;
    j->changed = j->changed || c->expires;
}

bool cookie_set(cookie_jar_t *j, bool tls, const char *host, const char *path, const char *header,
                int64_t now)
{
    cookie_t c;
    memset(&c, 0, sizeof(c));
    int pn = (int)strcspn(header, ";");
    const char *eq = memchr(header, '=', (size_t)pn);
    if (!eq || !trim_copy(header, (int)(eq - header), c.name, sizeof(c.name)) || !c.name[0] ||
        !trim_copy(eq + 1, pn - (int)(eq + 1 - header), c.value, sizeof(c.value))) {
        return false;
    }
    int64_t max_age = INT64_MIN, expires = 0;
    for (const char *a = header + pn; *a == ';';) {
        a = skip_ws(a + 1);
        int an = (int)strcspn(a, ";");
        const char *aeq = memchr(a, '=', (size_t)an);
        char key[16], val[80];
        int kn = aeq ? (int)(aeq - a) : an;
        if (trim_copy(a, kn, key, sizeof(key))) {
            if (!aeq || !trim_copy(aeq + 1, an - kn - 1, val, sizeof(val))) {
                val[0] = '\0';
            }
            if (!strcasecmp(key, "Domain") && val[0]) {
                const char *d = val[0] == '.' ? val + 1 : val;
                if (strlen(d) >= sizeof(c.domain)) {
                    return false;
                }
                memcpy(c.domain, d, strlen(d) + 1);
            } else if (!strcasecmp(key, "Path") && val[0] == '/' && strlen(val) < sizeof(c.path)) {
                memcpy(c.path, val, strlen(val) + 1);
            } else if (!strcasecmp(key, "Max-Age") && val[0]) {
                char *end;
                long long n = strtoll(val, &end, 10);
                if (*end == '\0') {
                    max_age = n;
                }
            } else if (!strcasecmp(key, "Expires")) {
                expires = parse_expires(val);
            } else if (!strcasecmp(key, "Secure")) {
                c.secure = true;
            }
        }
        a += an;
    }
    if (c.secure && !tls) {
        return false; /* only a secure page sets a secure cookie */
    }
    if (c.domain[0]) {
        for (char *p = c.domain; *p; p++) {
            *p = (char)tolower((unsigned char)*p);
        }
        if (!domain_match(host, c.domain) ||
            (strchr(c.domain, '.') == NULL && strcasecmp(host, c.domain) != 0)) {
            return false;
        }
    } else {
        c.host_only = true;
        snprintf(c.domain, sizeof(c.domain), "%s", host);
    }
    if (!c.path[0]) { /* the request's folder */
        int qn = (int)strcspn(path, "?");
        const char *last = NULL;
        for (const char *p = path; p < path + qn; p++) {
            if (*p == '/') {
                last = p;
            }
        }
        int n = last && last > path ? (int)(last - path) : 1;
        snprintf(c.path, sizeof(c.path), "%.*s", n < 63 ? n : 63, path[0] == '/' ? path : "/");
    }
    if (max_age != INT64_MIN) {
        c.expires = max_age <= 0 ? 1 : now + max_age;
    } else if (expires) {
        c.expires = expires <= now ? 1 : expires;
    }
    put(j, &c, now);
    return true;
}

int cookie_header(const cookie_jar_t *j, bool tls, const char *host, const char *path, int64_t now,
                  char *out, int cap)
{
    int qn = (int)strcspn(path, "?");
    bool used[COOKIE_MAX] = {false};
    int n = 0;
    if (cap > 0) {
        out[0] = '\0';
    }
    for (;;) { /* the longest path left first */
        int best = -1;
        for (int i = 0; i < j->n; i++) {
            const cookie_t *c = &j->c[i];
            if (used[i] || (c->expires && c->expires <= now) || (c->secure && !tls) ||
                !(c->host_only ? !strcasecmp(host, c->domain) : domain_match(host, c->domain)) ||
                !path_match(path, qn, c->path)) {
                continue;
            }
            if (best < 0 || strlen(c->path) > strlen(j->c[best].path)) {
                best = i;
            }
        }
        if (best < 0) {
            return n;
        }
        used[best] = true;
        const cookie_t *c = &j->c[best];
        int m = snprintf(out + n, (size_t)(cap - n), "%s%s=%s", n ? "; " : "", c->name, c->value);
        if (m < 0 || m >= cap - n) {
            out[n] = '\0'; /* does not fit: left out */
        } else {
            n += m;
        }
    }
}

int cookie_save(const cookie_jar_t *j, int64_t now, char *out, int cap)
{
    int n = 0;
    if (cap > 0) {
        out[0] = '\0';
    }
    for (int i = 0; i < j->n; i++) {
        const cookie_t *c = &j->c[i];
        if (!c->expires || c->expires <= now) {
            continue;
        }
        int m =
            snprintf(out + n, (size_t)(cap - n), "%s\t%d\t%s\t%d\t%lld\t%s\t%s\n", c->domain,
                     c->host_only, c->path, c->secure, (long long)c->expires, c->name, c->value);
        if (m < 0 || m >= cap - n) {
            out[n] = '\0';
            break;
        }
        n += m;
    }
    return n;
}

void cookie_load(cookie_jar_t *j, const char *text, int64_t now)
{
    bool was = j->changed;
    while (text && *text) {
        const char *end = strchr(text, '\n');
        int ln = end ? (int)(end - text) : (int)strlen(text);
        char line[COOKIE_VALUE_MAX + 200];
        if (ln < (int)sizeof(line)) {
            memcpy(line, text, (size_t)ln);
            line[ln] = '\0';
            char *f[7];
            int k = 0;
            for (char *p = line; k < 7; k++) {
                f[k] = p;
                char *tab = strchr(p, '\t');
                if (!tab) {
                    k++;
                    break;
                }
                *tab = '\0';
                p = tab + 1;
            }
            cookie_t c;
            memset(&c, 0, sizeof(c));
            if (k == 7 && strlen(f[0]) < sizeof(c.domain) && strlen(f[2]) < sizeof(c.path) &&
                strlen(f[5]) < sizeof(c.name) && strlen(f[6]) < sizeof(c.value) && f[5][0]) {
                strcpy(c.domain, f[0]);
                c.host_only = f[1][0] == '1';
                strcpy(c.path, f[2]);
                c.secure = f[3][0] == '1';
                c.expires = strtoll(f[4], NULL, 10);
                strcpy(c.name, f[5]);
                strcpy(c.value, f[6]);
                if (c.expires > now) {
                    put(j, &c, now);
                }
            }
        }
        text = end ? end + 1 : NULL;
    }
    j->changed = was;
}
