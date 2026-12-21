/*
 * mime.c — reading and writing e-mail messages (mime.h, docs/mail.md).
 */
#include "os/mime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "os/dt.h"
#include "ui/utf8.h"

/* ---- Small helpers ---------------------------------------------------------------------- */

static int lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

static bool ci_eqn(const char *a, const char *b, int n)
{
    for (int i = 0; i < n; i++)
        if (lower((unsigned char)a[i]) != lower((unsigned char)b[i]))
            return false;
    return true;
}

static bool ci_prefix(const char *s, const char *prefix)
{
    return ci_eqn(s, prefix, (int)strlen(prefix)) && strlen(s) >= strlen(prefix);
}

static bool is_ws(int c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = lower(c);
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}

static int b64val(int c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 26;
    if (c >= '0' && c <= '9')
        return c - '0' + 52;
    if (c == '+')
        return 62;
    if (c == '/')
        return 63;
    return -1;
}

/* A bounded string being built. */
typedef struct {
    char *p;
    int cap, len;
    bool full;
} buf_t;

static void buf_init(buf_t *b, char *p, int cap)
{
    b->p = p;
    b->cap = cap;
    b->len = 0;
    b->full = cap <= 0;
    if (cap > 0)
        p[0] = 0;
}

static void buf_put(buf_t *b, char c)
{
    if (b->len + 1 >= b->cap) {
        b->full = true;
        return;
    }
    b->p[b->len++] = c;
    b->p[b->len] = 0;
}

static void buf_cp(buf_t *b, uint32_t cp)
{
    /* Whole characters only: a cut never leaves half of one. */
    char t[4];
    int n;
    if (cp < 0x80) {
        t[0] = (char)cp;
        n = 1;
    } else if (cp < 0x800) {
        t[0] = (char)(0xC0 | (cp >> 6));
        t[1] = (char)(0x80 | (cp & 0x3F));
        n = 2;
    } else if (cp < 0x10000) {
        t[0] = (char)(0xE0 | (cp >> 12));
        t[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        t[2] = (char)(0x80 | (cp & 0x3F));
        n = 3;
    } else {
        t[0] = (char)(0xF0 | (cp >> 18));
        t[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        t[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        t[3] = (char)(0x80 | (cp & 0x3F));
        n = 4;
    }
    if (b->len + n >= b->cap) {
        b->full = true;
        return;
    }
    memcpy(b->p + b->len, t, (size_t)n);
    b->len += n;
    b->p[b->len] = 0;
}

/* Length of the valid UTF-8 sequence at s (n bytes left), or 0. */
static int utf8_seq(const unsigned char *s, int n)
{
    int len;
    if (s[0] < 0x80)
        return 1;
    if ((s[0] & 0xE0) == 0xC0 && s[0] >= 0xC2)
        len = 2;
    else if ((s[0] & 0xF0) == 0xE0)
        len = 3;
    else if ((s[0] & 0xF8) == 0xF0 && s[0] <= 0xF4)
        len = 4;
    else
        return 0;
    if (len > n)
        return 0;
    for (int i = 1; i < len; i++)
        if ((s[i] & 0xC0) != 0x80)
            return 0;
    return len;
}

/* ---- Character sets --------------------------------------------------------------------- */

enum { CS_UTF8, CS_1252, CS_UNKNOWN };

static const uint16_t cp1252_hi[32] = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178,
};

static uint32_t cp1252(unsigned char c)
{
    if (c >= 0x80 && c < 0xA0)
        return cp1252_hi[c - 0x80] ? cp1252_hi[c - 0x80] : '?';
    return c;
}

static int charset_of(const char *name, int n)
{
    if (n <= 0)
        return CS_1252; /* none given: US-ASCII by the rules, but be lenient */
    if ((n == 5 && ci_eqn(name, "utf-8", 5)) || (n == 4 && ci_eqn(name, "utf8", 4)))
        return CS_UTF8;
    if ((n == 8 && ci_eqn(name, "us-ascii", 8)) || (n >= 9 && ci_eqn(name, "iso-8859-", 9)) ||
        (n >= 12 && ci_eqn(name, "windows-1252", 12)) || (n == 6 && ci_eqn(name, "latin1", 6)) ||
        (n == 5 && ci_eqn(name, "ascii", 5)) || (n == 6 && ci_eqn(name, "cp1252", 6)))
        return CS_1252; /* ISO-8859-x other than 1/15 mostly differ only in letters above 0xA0 */
    return CS_UNKNOWN;
}

/* ---- Header fields ---------------------------------------------------------------------- */

/* End of the line starting at i (index of its '\n', or n). */
static int line_end(const char *m, int n, int i)
{
    while (i < n && m[i] != '\n')
        i++;
    return i;
}

int mime_body_start(const char *m, int n)
{
    int i = 0;
    while (i < n) {
        int e = line_end(m, n, i);
        int len = e - i;
        if (len > 0 && m[e - 1] == '\r')
            len--;
        if (len == 0)
            return e < n ? e + 1 : n;
        i = e + 1;
    }
    return n;
}

int mime_header(const char *m, int n, const char *name, char *out, int cap)
{
    int nl = (int)strlen(name);
    int hend = mime_body_start(m, n);
    int i = 0;
    while (i < hend) {
        int e = line_end(m, hend, i);
        if (e - i > nl && m[i + nl] == ':' && ci_eqn(m + i, name, nl)) {
            buf_t b;
            buf_init(&b, out, cap);
            int j = i + nl + 1;
            for (;;) {
                for (; j < e; j++) {
                    char c = m[j];
                    if (c == '\r')
                        continue;
                    if (c == '\t')
                        c = ' ';
                    if (c == ' ' && b.len == 0)
                        continue;
                    buf_put(&b, c);
                }
                /* A continuation line starts with a space or tab. */
                int k = e + 1;
                if (k < hend && (m[k] == ' ' || m[k] == '\t')) {
                    j = k;
                    e = line_end(m, hend, k);
                    continue;
                }
                break;
            }
            while (b.len > 0 && b.p[b.len - 1] == ' ')
                b.p[--b.len] = 0;
            return b.len;
        }
        i = e + 1;
    }
    if (cap > 0)
        out[0] = 0;
    return -1;
}

/* Bytes of raw header text into b: valid UTF-8 kept, other 8-bit bytes as Windows-1252. */
static void put_raw(buf_t *b, const char *s, int n)
{
    for (int i = 0; i < n;) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) {
            buf_put(b, (char)c);
            i++;
            continue;
        }
        int l = utf8_seq((const unsigned char *)s + i, n - i);
        if (l) {
            if (b->len + l >= b->cap) {
                b->full = true;
                return;
            }
            memcpy(b->p + b->len, s + i, (size_t)l);
            b->len += l;
            b->p[b->len] = 0;
            i += l;
        } else {
            buf_cp(b, cp1252(c));
            i++;
        }
    }
}

/* Decoded bytes in charset cs into b. */
static void put_cs(buf_t *b, int cs, const unsigned char *s, int n)
{
    if (cs == CS_UTF8) {
        put_raw(b, (const char *)s, n);
        return;
    }
    for (int i = 0; i < n; i++) {
        if (s[i] < 0x80)
            buf_put(b, (char)s[i]);
        else
            buf_cp(b, cs == CS_1252 ? cp1252(s[i]) : '?');
    }
}

/* One encoded word's text ("Q" or "B") decoded into raw bytes. Returns the length. */
static int decode_word(char enc, const char *t, int n, unsigned char *out, int cap)
{
    int o = 0;
    if (enc == 'B' || enc == 'b') {
        uint32_t acc = 0;
        int bits = 0;
        for (int i = 0; i < n && o < cap; i++) {
            int v = b64val((unsigned char)t[i]);
            if (v < 0)
                continue;
            acc = (acc << 6) | (uint32_t)v;
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                out[o++] = (unsigned char)(acc >> bits);
            }
        }
    } else {
        for (int i = 0; i < n && o < cap; i++) {
            char c = t[i];
            if (c == '_') {
                out[o++] = ' ';
            } else if (c == '=') {
                int h = i + 1 < n ? hexval((unsigned char)t[i + 1]) : -1;
                int l = i + 2 < n ? hexval((unsigned char)t[i + 2]) : -1;
                if (h >= 0 && l >= 0) {
                    out[o++] = (unsigned char)(h * 16 + l);
                    i += 2;
                } else {
                    out[o++] = '=';
                }
            } else {
                out[o++] = (unsigned char)c;
            }
        }
    }
    return o;
}

/* Parses "=?charset?E?text?=" at s; returns its length (0 if it isn't one). */
static int encoded_word(const char *s, int n, const char **cs, int *csn, char *enc,
                        const char **text, int *tn)
{
    if (n < 8 || s[0] != '=' || s[1] != '?')
        return 0;
    int i = 2;
    *cs = s + 2;
    while (i < n && s[i] != '?' && !is_ws((unsigned char)s[i]))
        i++;
    if (i >= n || s[i] != '?')
        return 0;
    *csn = (int)(s + i - *cs);
    /* RFC 2231 language suffix: "utf-8*en" */
    for (int k = 0; k < *csn; k++)
        if ((*cs)[k] == '*') {
            *csn = k;
            break;
        }
    if (i + 3 >= n || s[i + 2] != '?')
        return 0;
    *enc = s[i + 1];
    if (*enc != 'Q' && *enc != 'q' && *enc != 'B' && *enc != 'b')
        return 0;
    i += 3;
    *text = s + i;
    while (i + 1 < n && !(s[i] == '?' && s[i + 1] == '='))
        i++;
    if (i + 1 >= n)
        return 0;
    *tn = (int)(s + i - *text);
    return i + 2;
}

int mime_decode_words(const char *in, char *out, int cap)
{
    buf_t b;
    buf_init(&b, out, cap);
    int n = (int)strlen(in);
    int i = 0;
    bool last_word = false; /* the previous thing was an encoded word */
    while (i < n && !b.full) {
        const char *cs, *text;
        int csn, tn;
        char enc;
        int wl = encoded_word(in + i, n - i, &cs, &csn, &enc, &text, &tn);
        if (wl) {
            unsigned char raw[256];
            int rn = decode_word(enc, text, tn, raw, (int)sizeof(raw));
            put_cs(&b, charset_of(cs, csn), raw, rn);
            i += wl;
            last_word = true;
            continue;
        }
        /* Spaces between two encoded words are dropped. */
        if (last_word && is_ws((unsigned char)in[i])) {
            int j = i;
            while (j < n && is_ws((unsigned char)in[j]))
                j++;
            if (encoded_word(in + j, n - j, &cs, &csn, &enc, &text, &tn)) {
                i = j;
                continue;
            }
        }
        last_word = false;
        int j = i + 1;
        while (j < n && !(in[j] == '=' && j + 1 < n && in[j + 1] == '?') &&
               !is_ws((unsigned char)in[j]))
            j++;
        if (j < n && is_ws((unsigned char)in[j]))
            j++;
        put_raw(&b, in + i, j - i);
        i = j;
    }
    return b.len;
}

/* ---- Addresses -------------------------------------------------------------------------- */

static void trim_into(const char *s, int n, char *out, int cap)
{
    while (n > 0 && is_ws((unsigned char)*s)) {
        s++;
        n--;
    }
    while (n > 0 && is_ws((unsigned char)s[n - 1]))
        n--;
    if (n >= cap)
        n = cap - 1;
    if (n < 0)
        n = 0;
    memcpy(out, s, (size_t)n);
    out[n] = 0;
}

/* A display name: quotes and escapes removed, comments' parentheses dropped, decoded. */
static void name_into(const char *s, int n, char *out, int cap)
{
    char tmp[160];
    buf_t b;
    buf_init(&b, tmp, (int)sizeof(tmp));
    bool q = false;
    for (int i = 0; i < n; i++) {
        char c = s[i];
        if (c == '"') {
            q = !q;
            continue;
        }
        if (q && c == '\\' && i + 1 < n) {
            buf_put(&b, s[++i]);
            continue;
        }
        if (!q && (c == '(' || c == ')'))
            continue;
        buf_put(&b, c);
    }
    char t2[160];
    trim_into(tmp, b.len, t2, (int)sizeof(t2));
    mime_decode_words(t2, out, cap);
}

bool mime_addr_next(const char **p, char *name, int ncap, char *email, int ecap)
{
    const char *s = *p;
    for (;;) {
        while (*s && (is_ws((unsigned char)*s) || *s == ',' || *s == ';'))
            s++;
        if (!*s) {
            *p = s;
            return false;
        }
        /* The extent of this address (or group name). */
        const char *e = s;
        const char *lt = NULL, *gt = NULL, *paren = NULL, *paren_end = NULL;
        bool q = false;
        int depth = 0, angle = 0;
        bool group = false;
        for (; *e; e++) {
            char c = *e;
            if (q) {
                if (c == '\\' && e[1])
                    e++;
                else if (c == '"')
                    q = false;
                continue;
            }
            if (depth) {
                if (c == ')' && --depth == 0)
                    paren_end = e;
                else if (c == '(')
                    depth++;
                continue;
            }
            if (c == '"')
                q = true;
            else if (c == '(') {
                depth = 1;
                if (!paren)
                    paren = e;
            } else if (c == '<') {
                angle = 1;
                lt = e;
            } else if (c == '>' && angle) {
                angle = 0;
                gt = e;
            } else if (!angle && (c == ',' || c == ';'))
                break;
            else if (!angle && c == ':') {
                group = true;
                break;
            }
        }
        if (group) { /* "team:" — its members follow */
            s = e + 1;
            continue;
        }
        *p = e;
        if (lt) {
            const char *ee = gt ? gt : e;
            trim_into(lt + 1, (int)(ee - lt - 1), email, ecap);
            name_into(s, (int)(lt - s), name, ncap);
        } else {
            /* addr-spec, maybe with an old-style "(Name)" comment */
            char tmp[160];
            buf_t b;
            buf_init(&b, tmp, (int)sizeof(tmp));
            int d = 0;
            for (const char *c = s; c < e; c++) {
                if (*c == '(')
                    d++;
                else if (*c == ')' && d)
                    d--;
                else if (!d)
                    buf_put(&b, *c);
            }
            trim_into(tmp, b.len, email, ecap);
            if (paren && paren_end)
                name_into(paren + 1, (int)(paren_end - paren - 1), name, ncap);
            else if (ncap > 0)
                name[0] = 0;
        }
        if (!email[0] && !(name && name[0])) {
            s = e; /* nothing in it: on to the next (found by fuzzing: it looped for ever) */
            continue;
        }
        return true;
    }
}

void mime_addr_display(const char *list, char *out, int cap)
{
    char name[96], email[96];
    const char *p = list;
    if (!mime_addr_next(&p, name, (int)sizeof(name), email, (int)sizeof(email))) {
        if (cap > 0)
            out[0] = 0;
        return;
    }
    snprintf(out, (size_t)cap, "%s", name[0] ? name : email);
}

/* ---- Dates ------------------------------------------------------------------------------ */

static const char *const k_months[12] = {"jan", "feb", "mar", "apr", "may", "jun",
                                         "jul", "aug", "sep", "oct", "nov", "dec"};
static const char *const k_mon_cap[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                          "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char *const k_wdays[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

static bool read_int(const char **s, int *v, int maxd)
{
    int d = 0, x = 0;
    while (**s >= '0' && **s <= '9' && d < maxd) {
        x = x * 10 + (**s - '0');
        (*s)++;
        d++;
    }
    *v = x;
    return d > 0;
}

static void skip_cfws(const char **s)
{
    for (;;) {
        while (is_ws((unsigned char)**s) || **s == ',')
            (*s)++;
        if (**s == '(') {
            int d = 0;
            do {
                if (**s == '(')
                    d++;
                else if (**s == ')')
                    d--;
                (*s)++;
            } while (**s && d);
            continue;
        }
        return;
    }
}

bool mime_parse_date(const char *s, int64_t *utc)
{
    int day, mon = -1, year, hh, mm, ss = 0;
    skip_cfws(&s);
    if ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) { /* weekday */
        while ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z'))
            s++;
        skip_cfws(&s);
    }
    if (!read_int(&s, &day, 2))
        return false;
    skip_cfws(&s);
    for (int i = 0; i < 12; i++)
        if (ci_eqn(s, k_months[i], 3)) {
            mon = i + 1;
            break;
        }
    if (mon < 0)
        return false;
    while ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z'))
        s++;
    skip_cfws(&s);
    const char *ys = s;
    if (!read_int(&s, &year, 4))
        return false;
    if (s - ys <= 2)
        year += year < 50 ? 2000 : 1900;
    else if (s - ys == 3)
        year += 1900;
    skip_cfws(&s);
    if (!read_int(&s, &hh, 2) || *s != ':')
        return false;
    s++;
    if (!read_int(&s, &mm, 2))
        return false;
    if (*s == ':') {
        s++;
        read_int(&s, &ss, 2);
    }
    skip_cfws(&s);
    int off = 0;
    if (*s == '+' || *s == '-') {
        int sign = *s == '-' ? -1 : 1, z;
        s++;
        const char *zs = s;
        if (read_int(&s, &z, 4) && s - zs == 4)
            off = sign * ((z / 100) * 60 + z % 100);
    } else {
        static const struct {
            const char *n;
            int off;
        } zones[] = {{"EDT", -240}, {"EST", -300}, {"CDT", -300}, {"CST", -360},
                     {"MDT", -360}, {"MST", -420}, {"PDT", -420}, {"PST", -480}};
        for (unsigned i = 0; i < sizeof(zones) / sizeof(zones[0]); i++)
            if (ci_eqn(s, zones[i].n, 3))
                off = zones[i].off;
    }
    if (day < 1 || day > 31 || hh > 23 || mm > 59 || ss > 60 || year < 1970 || year > 9999)
        return false;
    int64_t t = (int64_t)dt_days_from_civil(year, mon, day) * 86400 + hh * 3600 + mm * 60 +
                (ss > 59 ? 59 : ss);
    *utc = t - (int64_t)off * 60;
    return true;
}

void mime_format_date(int64_t utc, int offset_min, char *out, int cap)
{
    dt_t d;
    dt_from_secs(utc + (int64_t)offset_min * 60, &d);
    int a = offset_min < 0 ? -offset_min : offset_min;
    snprintf(out, (size_t)cap, "%s, %02d %s %04d %02d:%02d:%02d %c%02d%02d", k_wdays[d.wday], d.day,
             k_mon_cap[d.month - 1], d.year, d.hour, d.min, d.sec, offset_min < 0 ? '-' : '+',
             a / 60, a % 60);
}

int mime_summary(const char *m, int n, mime_summary_t *s)
{
    char raw[512];
    memset(s, 0, sizeof(*s));
    if (n <= 0 || m[0] == '\n' || (m[0] == '\r' && n > 1 && m[1] == '\n'))
        return -1; /* the first line is blank: no header */
    if (mime_header(m, n, "From", raw, (int)sizeof(raw)) >= 0) {
        char name[96];
        const char *p = raw;
        if (mime_addr_next(&p, name, (int)sizeof(name), s->from_addr, (int)sizeof(s->from_addr)))
            snprintf(s->from, sizeof(s->from), "%s", name[0] ? name : s->from_addr);
    }
    if (mime_header(m, n, "Subject", raw, (int)sizeof(raw)) >= 0)
        mime_decode_words(raw, s->subject, (int)sizeof(s->subject));
    mime_header(m, n, "Message-ID", s->message_id, (int)sizeof(s->message_id));
    if (mime_header(m, n, "Date", raw, (int)sizeof(raw)) >= 0 && !mime_parse_date(raw, &s->date))
        s->date = 0;
    return 0;
}

/* ---- Content-Type and friends ----------------------------------------------------------- */

/* The bare value before the first ';' ("text/plain"), lowercased. */
static void ct_main(const char *v, char *out, int cap)
{
    int n = 0;
    while (*v == ' ')
        v++;
    while (*v && *v != ';' && !is_ws((unsigned char)*v) && n < cap - 1)
        out[n++] = (char)lower((unsigned char)*v++);
    out[n] = 0;
}

/* Percent-decodes an RFC 2231 value ("utf-8''na%C3%AFve" when first). */
static void pct_into(buf_t *raw, const char *s, int n)
{
    for (int i = 0; i < n; i++) {
        if (s[i] == '%' && i + 2 < n && hexval((unsigned char)s[i + 1]) >= 0 &&
            hexval((unsigned char)s[i + 2]) >= 0) {
            buf_put(raw,
                    (char)(hexval((unsigned char)s[i + 1]) * 16 + hexval((unsigned char)s[i + 2])));
            i += 2;
        } else {
            buf_put(raw, s[i]);
        }
    }
}

/*
 * A parameter of a Content-Type / Content-Disposition value, decoded to UTF-8:
 * key="value", key=value, RFC 2231 key*=charset''pct and continuations key*0, key*1*...
 * Returns true if found.
 */
static bool ct_param(const char *v, const char *key, char *out, int cap)
{
    int kl = (int)strlen(key);
    char raw[256];
    buf_t rb;
    buf_init(&rb, raw, (int)sizeof(raw));
    bool found = false, ext = false;
    int cs = CS_1252;
    for (int part = -1; part < 16; part++) {
        bool got = false;
        const char *s = strchr(v, ';');
        while (s) {
            s++;
            while (is_ws((unsigned char)*s))
                s++;
            const char *ns = s;
            while (*s && *s != '=' && *s != ';' && !is_ws((unsigned char)*s))
                s++;
            int nl = (int)(s - ns);
            while (is_ws((unsigned char)*s))
                s++;
            if (*s != '=') {
                s = strchr(s, ';');
                continue;
            }
            s++;
            while (is_ws((unsigned char)*s))
                s++;
            const char *vs = s;
            int vl;
            bool quoted = *s == '"';
            if (quoted) {
                vs = ++s;
                while (*s && *s != '"') {
                    if (*s == '\\' && s[1])
                        s++;
                    s++;
                }
                vl = (int)(s - vs);
                if (*s)
                    s++;
            } else {
                while (*s && *s != ';' && !is_ws((unsigned char)*s))
                    s++;
                vl = (int)(s - vs);
            }
            if (nl >= kl && ci_eqn(ns, key, kl)) {
                const char *rest = ns + kl;
                int rl = nl - kl;
                char want[8];
                bool match = false, star_end = false;
                if (part < 0) {
                    if (rl == 0) {
                        match = true;
                    } else if (rl == 1 && rest[0] == '*') {
                        match = true;
                        star_end = true;
                    }
                } else {
                    int wl = snprintf(want, sizeof(want), "*%d", part);
                    if (rl == wl && !memcmp(rest, want, (size_t)wl))
                        match = true;
                    else if (rl == wl + 1 && !memcmp(rest, want, (size_t)wl) && rest[wl] == '*') {
                        match = true;
                        star_end = true;
                    }
                }
                if (match) {
                    got = true;
                    if (star_end) {
                        if (part <= 0) {
                            /* charset'language'value */
                            const char *q1 = memchr(vs, '\'', (size_t)vl);
                            const char *q2 =
                                q1 ? memchr(q1 + 1, '\'', (size_t)(vs + vl - q1 - 1)) : NULL;
                            if (q1 && q2) {
                                cs = charset_of(vs, (int)(q1 - vs));
                                vl -= (int)(q2 + 1 - vs);
                                vs = q2 + 1;
                            }
                        }
                        ext = true;
                        pct_into(&rb, vs, vl);
                    } else if (quoted) {
                        for (int i = 0; i < vl; i++) {
                            if (vs[i] == '\\' && i + 1 < vl)
                                i++;
                            buf_put(&rb, vs[i]);
                        }
                    } else {
                        for (int i = 0; i < vl; i++)
                            buf_put(&rb, vs[i]);
                    }
                    break;
                }
            }
            s = strchr(s, ';');
        }
        if (got)
            found = true;
        if (part < 0 && got)
            break; /* a plain key or key*: no continuations */
        if (part >= 0 && !got)
            break;
    }
    if (!found) {
        if (cap > 0)
            out[0] = 0;
        return false;
    }
    if (ext) {
        buf_t ob;
        buf_init(&ob, out, cap);
        put_cs(&ob, cs, (const unsigned char *)raw, rb.len);
    } else {
        mime_decode_words(raw, out, cap); /* some mailers put encoded words in names */
    }
    return true;
}

/* ---- Body text: decoding chain ---------------------------------------------------------- */

enum { TE_PLAIN, TE_QP, TE_B64 };

typedef struct {
    buf_t out;
    int cs;
    /* charset layer: a UTF-8 sequence being collected (to fall back on 1252 if invalid) */
    unsigned char u8[4];
    int u8n, u8want;
    /* text layer */
    bool html, flowed, delsp;
    bool line_start;
    /* html layer */
    int hstate;
    char tag[16];
    int taglen;
    bool tag_name_done;
    char tq; /* quote inside a tag */
    char ent[12];
    int entlen;
    int skip;  /* html: inside <style> / <script> / <head> */
    int qdrop; /* flowed text: dropping the quote marks after a soft break (1, 2: after '>') */
    bool ws_pending;
    int comment_dash;
    char attrs[200]; /* the tag's text after its name */
    int attrlen;
    char hide_tag[12]; /* an element hidden by its style (newsletters' preheaders) */
    int hide_depth;
    uint8_t ol[4]; /* open lists: 0 bullets, else the next number */
    int lists;
    bool marks; /* _italic_ and **bold** written (mime_body_marks) */
    int ital, bold;
    bool ital_shown, bold_shown;
    bool links_only; /* the second pass: only the list of links */
    bool in_link;
    int nlinks;
    char href[200];
    char ltext[200]; /* the link's text so far */
    int ltextlen;
} dec_t;

static int out_last(dec_t *d)
{
    return d->out.len ? (unsigned char)d->out.p[d->out.len - 1] : '\n';
}

static void out_newlines(dec_t *d, int want)
{
    /* Ends the line, leaving at most `want` line ends in a row (no blank lines at the start). */
    if (d->out.len == 0)
        return;
    while (d->out.len && d->out.p[d->out.len - 1] == ' ')
        d->out.p[--d->out.len] = 0;
    int have = 0;
    for (int i = d->out.len - 1; i >= 0 && d->out.p[i] == '\n'; i--)
        have++;
    for (; have < want; have++)
        buf_put(&d->out, '\n');
}

/* ---- HTML to text ---- */

enum { H_TEXT, H_TAG, H_ENT, H_COMMENT };

static void html_text_cp(dec_t *d, uint32_t cp)
{
    if (d->skip || d->hide_depth)
        return;
    if (d->in_link && d->ltextlen < (int)sizeof(d->ltext) - 5) {
        if (d->ws_pending && d->ltextlen)
            d->ltext[d->ltextlen++] = ' ';
        if (cp < 0x80) {
            d->ltext[d->ltextlen++] = (char)cp;
        } else {
            d->ltext[d->ltextlen++] = '?'; /* (only compared with the address) */
        }
    }
    if (d->links_only) {
        d->ws_pending = false;
        return;
    }
    if (d->ws_pending) {
        int l = out_last(d);
        if (l != '\n' && l != ' ')
            buf_put(&d->out, ' ');
        d->ws_pending = false;
    }
    if (d->marks) {
        if (d->bold > 0 && !d->bold_shown) {
            buf_put(&d->out, '*');
            buf_put(&d->out, '*');
            d->bold_shown = true;
        }
        if (d->ital > 0 && !d->ital_shown) {
            buf_put(&d->out, '_');
            d->ital_shown = true;
        }
        if (cp == '*' || cp == '_' || cp == '\\')
            buf_put(&d->out, '\\'); /* shown as is, not as a mark */
    }
    buf_cp(&d->out, cp);
}

/* Closes the emphasis marks written so far: inner first ("**_x_**"). */
static void close_marks(dec_t *d, bool ital, bool bold)
{
    if ((ital || bold) && d->ital_shown) {
        buf_put(&d->out, '_');
        d->ital_shown = false;
    }
    if (bold && d->bold_shown) {
        buf_put(&d->out, '*');
        buf_put(&d->out, '*');
        d->bold_shown = false;
    }
}

/* Ends the line (want 1) or the paragraph (2), closing the marks first: the viewer starts
 * each line plain, and they open again before the next text. */
static void html_break(dec_t *d, int want)
{
    close_marks(d, true, true);
    d->ws_pending = false;
    if (want == 0)
        buf_put(&d->out, '\n');
    else
        out_newlines(d, want);
}

static int lower_c(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

/* Attribute `name`'s value from the tag's text into out (a few entities decoded); its
 * length, or -1 if absent (0: present without a value). */
static int tag_attr(const dec_t *d, const char *name, char *out, int cap)
{
    const char *a = d->attrs;
    int n = d->attrlen, nl = (int)strlen(name);
    for (int i = 0; i + nl <= n; i++) {
        if (i > 0 && a[i - 1] != ' ' && a[i - 1] != '\t' && a[i - 1] != '\n' && a[i - 1] != '\r' &&
            a[i - 1] != '"' && a[i - 1] != '\'')
            continue;
        int k = 0;
        while (k < nl && lower_c((unsigned char)a[i + k]) == name[k])
            k++;
        if (k < nl)
            continue;
        int j = i + nl;
        while (j < n && a[j] == ' ')
            j++;
        if (j >= n || a[j] != '=') {
            if (j < n && a[j] != ' ' && a[j] != '/' && a[j] != '>' && i + nl == j)
                continue; /* a longer name */
            if (cap)
                out[0] = 0;
            return 0;
        }
        j++;
        while (j < n && a[j] == ' ')
            j++;
        char q = j < n && (a[j] == '"' || a[j] == '\'') ? a[j++] : 0;
        int o = 0;
        while (j < n && (q ? a[j] != q : (a[j] != ' ' && a[j] != '>'))) {
            if (a[j] == '&' && !strncmp(a + j, "&amp;", 5)) {
                if (o < cap - 1)
                    out[o++] = '&';
                j += 5;
                continue;
            }
            if (o < cap - 1)
                out[o++] = a[j];
            j++;
        }
        out[o] = 0;
        return o;
    }
    return -1;
}

/* Whether the tag's style or attributes hide its element. */
static bool tag_hidden(const dec_t *d)
{
    char st[200];
    if (tag_attr(d, "hidden", st, sizeof(st)) >= 0)
        return true;
    if (tag_attr(d, "style", st, sizeof(st)) <= 0)
        return false;
    int k = 0;
    for (int i = 0; st[i]; i++)
        if (st[i] != ' ')
            st[k++] = (char)lower_c((unsigned char)st[i]);
    st[k] = 0;
    return strstr(st, "display:none") || strstr(st, "mso-hide:all") ||
           strstr(st, "visibility:hidden") || strstr(st, "max-height:0") ||
           strstr(st, "font-size:0") || strstr(st, "opacity:0;") ||
           (k >= 9 && !strcmp(st + k - 9, "opacity:0"));
}

static bool void_tag(const char *nm)
{
    return !strcmp(nm, "br") || !strcmp(nm, "img") || !strcmp(nm, "hr") || !strcmp(nm, "meta") ||
           !strcmp(nm, "input") || !strcmp(nm, "link") || !strcmp(nm, "wbr") ||
           !strcmp(nm, "area") || !strcmp(nm, "col") || !strcmp(nm, "source");
}

/* Whether the link's text is its address (no number needed). */
static bool link_is_text(const dec_t *d)
{
    const char *h = d->href, *t = d->ltext;
    int tn = d->ltextlen;
    while (tn > 0 && (t[tn - 1] == ' ' || t[tn - 1] == '/'))
        tn--;
    for (int pass = 0; pass < 3; pass++) {
        const char *x = h;
        if (pass == 1 && !strncmp(x, "https://", 8))
            x += 8;
        else if (pass == 1 && !strncmp(x, "http://", 7))
            x += 7;
        else if (pass == 2 && !strncmp(x, "mailto:", 7))
            x += 7;
        else if (pass)
            continue;
        int xn = (int)strlen(x);
        while (xn > 0 && x[xn - 1] == '/')
            xn--;
        if (xn == tn && !strncmp(x, t, (size_t)tn))
            return true;
    }
    return false;
}

/* Takes the utm_ tracking parameters out of an address's query, in place. */
static void drop_tracking(char *u)
{
    char *q = strchr(u, '?');
    if (!q)
        return;
    char *w = q + 1, *r = q + 1;
    while (*r && *r != '#') {
        char *e = r;
        while (*e && *e != '&' && *e != '#')
            e++;
        bool drop = !strncmp(r, "utm_", 4);
        if (!drop) {
            if (w > q + 1)
                *w++ = '&';
            memmove(w, r, (size_t)(e - r));
            w += e - r;
        }
        r = *e == '&' ? e + 1 : e;
    }
    if (w == q + 1)
        w = q; /* nothing left: no "?" */
    memmove(w, r, strlen(r) + 1);
}

static void put_str(dec_t *d, const char *s)
{
    for (; *s; s++)
        buf_put(&d->out, *s);
}

/* An <a>: its start (an address worth listing) or its end (its number after the text, or
 * on the second pass its line in the list). */
static void html_link(dec_t *d, bool close)
{
    if (!close) {
        d->in_link = false;
        if (tag_attr(d, "href", d->href, sizeof(d->href)) > 0 &&
            (!strncmp(d->href, "http://", 7) || !strncmp(d->href, "https://", 8))) {
            d->in_link = true;
            d->ltextlen = 0;
        }
        return;
    }
    if (!d->in_link)
        return;
    d->in_link = false;
    d->ltext[d->ltextlen] = 0;
    if (!d->ltextlen || link_is_text(d))
        return;
    char num[16];
    snprintf(num, sizeof(num), "[%d]", ++d->nlinks);
    if (d->links_only) {
        drop_tracking(d->href);
        put_str(d, num);
        buf_put(&d->out, ' ');
        put_str(d, d->href);
        buf_put(&d->out, '\n');
    } else {
        close_marks(d, true, true); /* the number plain, after the text */
        buf_put(&d->out, ' ');
        put_str(d, num);
    }
}

static void html_tag_done(dec_t *d)
{
    char t[16];
    int n = d->taglen;
    memcpy(t, d->tag, (size_t)n);
    t[n] = 0;
    bool close = t[0] == '/';
    const char *nm = close ? t + 1 : t;
    if (!strcmp(nm, "style") || !strcmp(nm, "script") || !strcmp(nm, "head") ||
        !strcmp(nm, "title")) {
        if (close) {
            if (d->skip)
                d->skip--;
        } else {
            d->skip++;
        }
        return;
    }
    if (d->skip)
        return;
    if (d->hide_depth) { /* inside a hidden element: only its own kind counts */
        if (!strcmp(nm, d->hide_tag))
            d->hide_depth += close ? -1 : 1;
        return;
    }
    if (!close && tag_hidden(d)) {
        if (!void_tag(nm) && strlen(nm) < sizeof(d->hide_tag)) {
            strcpy(d->hide_tag, nm);
            d->hide_depth = 1;
        }
        return;
    }
    if (!strcmp(nm, "a")) {
        html_link(d, close);
        return;
    }
    if (d->links_only)
        return;
    bool head = nm[0] == 'h' && nm[1] >= '1' && nm[1] <= '4' && !nm[2];
    bool it = !strcmp(nm, "em") || !strcmp(nm, "i") || !strcmp(nm, "cite");
    bool bo = !strcmp(nm, "b") || !strcmp(nm, "strong");
    if ((it || bo) && d->marks) {
        int *depth = it ? &d->ital : &d->bold;
        if (!close)
            (*depth)++;
        else if (*depth > 0 && --*depth == 0)
            close_marks(d, it, bo);
        return;
    }
    if (!strcmp(nm, "img")) {
        char alt[80], wd[8];
        if (tag_attr(d, "width", wd, sizeof(wd)) > 0 && atoi(wd) <= 2)
            return; /* a tracking pixel */
        int an = tag_attr(d, "alt", alt, sizeof(alt));
        while (an > 0 && alt[an - 1] == ' ')
            alt[--an] = 0;
        if (an > 0) {
            html_text_cp(d, '[');
            for (int i = 0; i < an;) {
                int used;
                uint32_t cp = utf8_decode(alt + i, an - i, &used);
                html_text_cp(d, cp);
                i += used > 0 ? used : 1;
            }
            html_text_cp(d, ']');
        }
        return;
    }
    if (!strcmp(nm, "br")) {
        html_break(d, 0);
    } else if (head || !strcmp(nm, "p") || !strcmp(nm, "blockquote") || !strcmp(nm, "table") ||
               !strcmp(nm, "ul") || !strcmp(nm, "ol") || !strcmp(nm, "hr")) {
        html_break(d, 2);
        if (head && d->marks) /* a heading in bold */
            d->bold += close ? (d->bold > 0 ? -1 : 0) : 1;
        if (!strcmp(nm, "ul") || !strcmp(nm, "ol")) {
            if (!close && d->lists < 4)
                d->ol[d->lists++] = nm[0] == 'o' ? 1 : 0;
            else if (close && d->lists > 0)
                d->lists--;
        }
    } else if (!strcmp(nm, "div") || !strcmp(nm, "tr") || !strcmp(nm, "h5") || !strcmp(nm, "h6") ||
               !strcmp(nm, "pre")) {
        html_break(d, 1);
    } else if (!strcmp(nm, "li") && !close) {
        html_break(d, 1);
        uint8_t *num = d->lists > 0 ? &d->ol[d->lists - 1] : NULL;
        if (num && *num) {
            char lab[8];
            snprintf(lab, sizeof(lab), "%u. ", (unsigned)(*num)++);
            put_str(d, lab);
        } else {
            buf_put(&d->out, '-');
            buf_put(&d->out, ' ');
        }
    } else if (!strcmp(nm, "td") || !strcmp(nm, "th")) {
        if (!close)
            d->ws_pending = true;
    }
}

static uint32_t entity(const char *e)
{
    static const struct {
        const char *n;
        uint16_t cp;
    } k[] = {{"amp", '&'},       {"lt", '<'},       {"gt", '>'},       {"quot", '"'},
             {"apos", '\''},     {"nbsp", ' '},     {"mdash", 0x2014}, {"ndash", 0x2013},
             {"hellip", 0x2026}, {"rsquo", 0x2019}, {"lsquo", 0x2018}, {"ldquo", 0x201C},
             {"rdquo", 0x201D},  {"copy", 0xA9},    {"reg", 0xAE},     {"trade", 0x2122},
             {"bull", 0x2022},   {"middot", 0xB7},  {"eacute", 0xE9},  {"euro", 0x20AC},
             {"zwnj", 0},        {"shy", 0}};
    if (e[0] == '#') {
        unsigned long v = 0;
        if (e[1] == 'x' || e[1] == 'X') {
            for (const char *c = e + 2; *c; c++) {
                int h = hexval((unsigned char)*c);
                if (h < 0)
                    return '?';
                v = v * 16 + (unsigned long)h;
            }
        } else {
            for (const char *c = e + 1; *c; c++) {
                if (*c < '0' || *c > '9')
                    return '?';
                v = v * 10 + (unsigned long)(*c - '0');
            }
        }
        if (v == 0xA0)
            return ' ';
        return v > 0 && v < 0x110000 ? (uint32_t)v : '?';
    }
    for (unsigned i = 0; i < sizeof(k) / sizeof(k[0]); i++)
        if (!strcmp(e, k[i].n))
            return k[i].cp ? k[i].cp : 0xFFFFFFFF;
    return 0;
}

/* A character of the tag's text after its name, kept as UTF-8. */
static void attr_cp(dec_t *d, uint32_t c)
{
    buf_t b = {d->attrs, (int)sizeof(d->attrs), d->attrlen, false};
    buf_cp(&b, c);
    d->attrlen = b.len;
}

static void html_cp(dec_t *d, uint32_t c)
{
    switch (d->hstate) {
    case H_TEXT:
        if (c == '<') {
            d->hstate = H_TAG;
            d->taglen = 0;
            d->attrlen = 0;
            d->tag_name_done = false;
            d->tq = 0;
        } else if (c == '&') {
            d->hstate = H_ENT;
            d->entlen = 0;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            d->ws_pending = true;
        } else {
            html_text_cp(d, c);
        }
        break;
    case H_TAG:
        if (d->tq) {
            attr_cp(d, c);
            if (c == (uint32_t)d->tq)
                d->tq = 0;
            break;
        }
        if (c == '>') {
            d->hstate = H_TEXT;
            html_tag_done(d);
            break;
        }
        if (d->taglen == 3 && !memcmp(d->tag, "!--", 3)) {
            d->hstate = H_COMMENT;
            d->comment_dash = 0;
            break;
        }
        if (!d->tag_name_done) {
            bool namech = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == '/' || c == '!' || c == '-';
            if (namech && d->taglen < (int)sizeof(d->tag) - 1)
                d->tag[d->taglen++] = (char)lower((int)c);
            else
                d->tag_name_done = true;
        } else {
            attr_cp(d, c == '\t' || c == '\n' || c == '\r' ? ' ' : c);
            if (c == '"' || c == '\'')
                d->tq = (char)c;
        }
        if (d->taglen && d->tag[d->taglen - 1] == '/' && d->taglen > 1)
            d->tag_name_done = true; /* "<br/>" */
        if (d->tag_name_done && d->taglen > 1 && d->tag[d->taglen - 1] == '/')
            d->taglen--;
        break;
    case H_COMMENT:
        if (c == '-')
            d->comment_dash++;
        else if (c == '>' && d->comment_dash >= 2)
            d->hstate = H_TEXT;
        else
            d->comment_dash = 0;
        break;
    case H_ENT:
        if (c == ';' || d->entlen >= (int)sizeof(d->ent) - 1 ||
            !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '#')) {
            d->ent[d->entlen] = 0;
            uint32_t cp = entity(d->ent);
            d->hstate = H_TEXT;
            if (cp == 0xFFFFFFFF) {
                /* drawn as nothing */
            } else if (cp && c == ';') {
                if (cp == ' ')
                    d->ws_pending = true;
                else
                    html_text_cp(d, cp);
            } else {
                html_text_cp(d, '&');
                for (int i = 0; i < d->entlen; i++)
                    html_text_cp(d, (unsigned char)d->ent[i]);
                if (c != ';')
                    html_cp(d, c);
                else
                    html_text_cp(d, ';');
            }
        } else {
            d->ent[d->entlen++] = (char)c;
        }
        break;
    }
}

/* ---- Plain text (format=flowed aware) ---- */

static void text_cp(dec_t *d, uint32_t c)
{
    if (c == '\r')
        return;
    if (c == '\n') {
        if (d->flowed && out_last(d) == ' ' && !d->line_start) {
            /* A soft line break, unless the line is the signature separator "-- ". */
            int n = d->out.len;
            int ls = n;
            while (ls > 0 && d->out.p[ls - 1] != '\n')
                ls--;
            bool sig = n - ls == 3 && !memcmp(d->out.p + ls, "-- ", 3);
            if (!sig) {
                if (d->delsp)
                    d->out.p[--d->out.len] = 0;
                d->line_start = true;
                d->qdrop = 1; /* the next line's quote marks repeat this one's: drop them */
                return;
            }
        }
        buf_put(&d->out, '\n');
        d->line_start = true;
        d->qdrop = 0;
        return;
    }
    if (d->line_start) {
        if (d->flowed && d->qdrop && (c == '>' || (c == ' ' && d->qdrop == 2))) {
            if (c == '>')
                d->qdrop = 2; /* a space may follow the marks */
            else
                d->qdrop = 0;
            return;
        }
        d->qdrop = 0;
        if (d->flowed && c == ' ') { /* space-stuffing */
            d->line_start = false;
            return;
        }
        d->line_start = false;
    }
    buf_cp(&d->out, c);
}

static void dec_cp(dec_t *d, uint32_t cp)
{
    if (d->html)
        html_cp(d, cp);
    else
        text_cp(d, cp);
}

/* Charset layer: one decoded byte. */
static void dec_byte(dec_t *d, unsigned char c)
{
    if (d->cs != CS_UTF8) {
        dec_cp(d, c < 0x80 ? c : (d->cs == CS_1252 ? cp1252(c) : '?'));
        return;
    }
    if (d->u8n) {
        if ((c & 0xC0) == 0x80) {
            d->u8[d->u8n++] = c;
            if (d->u8n == d->u8want) {
                uint32_t cp;
                if (d->u8want == 2)
                    cp = ((uint32_t)(d->u8[0] & 0x1F) << 6) | (d->u8[1] & 0x3F);
                else if (d->u8want == 3)
                    cp = ((uint32_t)(d->u8[0] & 0x0F) << 12) | ((uint32_t)(d->u8[1] & 0x3F) << 6) |
                         (d->u8[2] & 0x3F);
                else
                    cp = ((uint32_t)(d->u8[0] & 0x07) << 18) | ((uint32_t)(d->u8[1] & 0x3F) << 12) |
                         ((uint32_t)(d->u8[2] & 0x3F) << 6) | (d->u8[3] & 0x3F);
                d->u8n = 0;
                dec_cp(d, cp);
            }
            return;
        }
        /* Broken sequence: its bytes as Windows-1252. */
        for (int i = 0; i < d->u8n; i++)
            dec_cp(d, cp1252(d->u8[i]));
        d->u8n = 0;
    }
    if (c < 0x80) {
        dec_cp(d, c);
    } else if ((c & 0xE0) == 0xC0 && c >= 0xC2) {
        d->u8[0] = c, d->u8n = 1, d->u8want = 2;
    } else if ((c & 0xF0) == 0xE0) {
        d->u8[0] = c, d->u8n = 1, d->u8want = 3;
    } else if ((c & 0xF8) == 0xF0 && c <= 0xF4) {
        d->u8[0] = c, d->u8n = 1, d->u8want = 4;
    } else {
        dec_cp(d, cp1252(c));
    }
}

/* Transfer-encoding layer. */
static void dec_body(dec_t *d, const char *s, int n, int te)
{
    if (te == TE_B64) {
        uint32_t acc = 0;
        int bits = 0;
        for (int i = 0; i < n && !d->out.full; i++) {
            int v = b64val((unsigned char)s[i]);
            if (v < 0)
                continue;
            acc = (acc << 6) | (uint32_t)v;
            bits += 6;
            if (bits >= 8) {
                bits -= 8;
                dec_byte(d, (unsigned char)(acc >> bits));
            }
        }
    } else if (te == TE_QP) {
        for (int i = 0; i < n && !d->out.full; i++) {
            char c = s[i];
            if (c == '=') {
                if (i + 2 < n && hexval((unsigned char)s[i + 1]) >= 0 &&
                    hexval((unsigned char)s[i + 2]) >= 0) {
                    dec_byte(d, (unsigned char)(hexval((unsigned char)s[i + 1]) * 16 +
                                                hexval((unsigned char)s[i + 2])));
                    i += 2;
                    continue;
                }
                /* soft line break: "=" then optional spaces then CRLF */
                int j = i + 1;
                while (j < n && (s[j] == ' ' || s[j] == '\t'))
                    j++;
                if (j < n && s[j] == '\r')
                    j++;
                if (j >= n || s[j] == '\n') {
                    i = j;
                    continue;
                }
                dec_byte(d, '=');
                continue;
            }
            dec_byte(d, (unsigned char)c);
        }
    } else {
        for (int i = 0; i < n && !d->out.full; i++)
            dec_byte(d, (unsigned char)s[i]);
    }
    for (int i = 0; i < d->u8n; i++)
        dec_cp(d, cp1252(d->u8[i]));
    d->u8n = 0;
}

/* ---- Walking the parts ------------------------------------------------------------------ */

typedef struct {
    const char *p; /* body */
    int n;
    int te, cs;
    bool flowed, delsp;
} textref_t;

typedef struct {
    textref_t plain, html;
    mime_body_t *b;
} walk_t;

static int te_of(const char *m, int n)
{
    char v[32];
    if (mime_header(m, n, "Content-Transfer-Encoding", v, (int)sizeof(v)) < 0)
        return TE_PLAIN;
    if (ci_prefix(v, "quoted-printable"))
        return TE_QP;
    if (ci_prefix(v, "base64"))
        return TE_B64;
    return TE_PLAIN;
}

/* Index of the next line at or after `from` that starts with "--boundary", or -1. */
static int find_delim(const char *p, int n, int from, const char *bd, int bl)
{
    for (int i = from; i + 2 + bl <= n; i++) {
        if ((i == 0 || p[i - 1] == '\n') && p[i] == '-' && p[i + 1] == '-' &&
            !memcmp(p + i + 2, bd, (size_t)bl))
            return i;
        /* jump to the next line */
        const char *nl = memchr(p + i, '\n', (size_t)(n - i));
        if (!nl)
            return -1;
        i = (int)(nl - p);
    }
    return -1;
}

static void add_attach(walk_t *w, const char *ctype, const char *name, const char *body, int bn,
                       int te)
{
    mime_body_t *b = w->b;
    if (b->n_attach >= MIME_ATTACH_MAX) {
        b->more_attach++;
        return;
    }
    mime_attach_t *a = &b->attach[b->n_attach++];
    snprintf(a->name, sizeof(a->name), "%s", name);
    snprintf(a->type, sizeof(a->type), "%s", ctype);
    if (te == TE_B64) {
        int nl = 0;
        for (int i = 0; i < bn; i++)
            if (body[i] == '\n' || body[i] == '\r' || body[i] == '=')
                nl++;
        a->size = (uint32_t)((bn - nl) / 4 * 3);
    } else {
        a->size = (uint32_t)bn;
    }
}

static void walk(walk_t *w, const char *m, int n, int depth)
{
    char ct_raw[400], ct[48], cd_raw[300], cd[24], fname[64];
    int hs = mime_body_start(m, n);
    const char *body = m + hs;
    int bn = n - hs;
    if (mime_header(m, hs, "Content-Type", ct_raw, (int)sizeof(ct_raw)) < 0)
        strcpy(ct_raw, "text/plain");
    ct_main(ct_raw, ct, (int)sizeof(ct));
    if (!ct[0] || !strchr(ct, '/'))
        strcpy(ct, "text/plain");
    cd[0] = 0;
    fname[0] = 0;
    if (mime_header(m, hs, "Content-Disposition", cd_raw, (int)sizeof(cd_raw)) >= 0) {
        ct_main(cd_raw, cd, (int)sizeof(cd));
        ct_param(cd_raw, "filename", fname, (int)sizeof(fname));
    }
    if (!fname[0])
        ct_param(ct_raw, "name", fname, (int)sizeof(fname));

    if (!strncmp(ct, "multipart/", 10)) {
        char bd[80];
        if (depth >= 4 || !ct_param(ct_raw, "boundary", bd, (int)sizeof(bd)) || !bd[0])
            return;
        int bl = (int)strlen(bd);
        int at = find_delim(body, bn, 0, bd, bl);
        while (at >= 0) {
            int le = line_end(body, bn, at);
            if (at + 2 + bl + 1 < bn && body[at + 2 + bl] == '-' && body[at + 3 + bl] == '-')
                return; /* the closing delimiter */
            int start = le < bn ? le + 1 : bn;
            int next = find_delim(body, bn, start, bd, bl);
            int end;
            if (next < 0) {
                end = bn;
                w->b->cut = true; /* ran off the end: a partial message */
            } else {
                end = next;
                if (end > start && body[end - 1] == '\n')
                    end--;
                if (end > start && body[end - 1] == '\r')
                    end--;
            }
            if (end > start)
                walk(w, body + start, end - start, depth + 1);
            at = next;
        }
        return;
    }
    int te = te_of(m, hs);
    bool text = !strncmp(ct, "text/", 5);
    bool attach = !strcmp(cd, "attachment") || !text || (fname[0] && strcmp(cd, "inline") != 0);
    bool plain = !strcmp(ct, "text/plain"), html = !strcmp(ct, "text/html");
    if (!attach && (plain || html)) {
        textref_t *t = plain ? &w->plain : &w->html;
        if (t->p)
            return; /* only the first of each: later ones are usually alternatives */
        char cs[40], fmt[16], dsp[8];
        ct_param(ct_raw, "charset", cs, (int)sizeof(cs));
        ct_param(ct_raw, "format", fmt, (int)sizeof(fmt));
        ct_param(ct_raw, "delsp", dsp, (int)sizeof(dsp));
        t->p = body;
        t->n = bn;
        t->te = te;
        t->cs = charset_of(cs, (int)strlen(cs));
        t->flowed = ci_prefix(fmt, "flowed");
        t->delsp = ci_prefix(dsp, "yes");
        return;
    }
    if (!strcmp(ct, "message/rfc822") && !fname[0])
        strcpy(fname, "message.eml");
    if (attach || !(plain || html))
        add_attach(w, ct, fname, body, bn, te);
}

static void trim_end(buf_t *o)
{
    while (o->len && (o->p[o->len - 1] == '\n' || o->p[o->len - 1] == ' '))
        o->p[--o->len] = 0;
}

static int body(const char *m, int n, char *out, int cap, mime_body_t *b, bool marks)
{
    walk_t w;
    memset(&w, 0, sizeof(w));
    memset(b, 0, sizeof(*b));
    w.b = b;
    walk(&w, m, n, 0);
    dec_t d;
    memset(&d, 0, sizeof(d));
    buf_init(&d.out, out, cap);
    d.line_start = true;
    const textref_t *t = w.plain.p ? &w.plain : (w.html.p ? &w.html : NULL);
    if (t) {
        d.cs = t->cs;
        d.html = t == &w.html;
        d.flowed = t->flowed && !d.html;
        d.delsp = t->delsp;
        d.marks = marks && d.html;
        b->html = d.html;
        dec_body(&d, t->p, t->n, t->te);
        close_marks(&d, true, true);
        trim_end(&d.out);
        /* leading blank lines */
        int lead = 0;
        while (lead < d.out.len && (d.out.p[lead] == '\n' || d.out.p[lead] == ' '))
            lead++;
        if (lead) {
            memmove(d.out.p, d.out.p + lead, (size_t)(d.out.len - lead + 1));
            d.out.len -= lead;
        }
        if (d.html && d.nlinks > 0 && !d.out.full) {
            /* the links numbered in the text, listed under a rule: a second pass */
            static const char rule[] = "\n\n---\n";
            for (const char *r = rule; *r; r++)
                buf_put(&d.out, *r);
            dec_t *l = &d; /* the same decoder again, its output kept */
            buf_t keep = d.out;
            memset(l, 0, sizeof(*l));
            l->out = keep;
            l->line_start = true;
            l->cs = t->cs;
            l->html = true;
            l->links_only = true;
            dec_body(l, t->p, t->n, t->te);
            trim_end(&l->out);
        }
    }
    b->len = d.out.len;
    b->truncated = d.out.full;
    return d.out.len;
}

int mime_body(const char *m, int n, char *out, int cap, mime_body_t *b)
{
    return body(m, n, out, cap, b, false);
}

int mime_body_marks(const char *m, int n, char *out, int cap, mime_body_t *b)
{
    return body(m, n, out, cap, b, true);
}

/* ---- Writing ---------------------------------------------------------------------------- */

static bool has_8bit(const char *s)
{
    for (; s && *s; s++)
        if ((unsigned char)*s >= 0x80)
            return true;
    return false;
}

static void put_encoded_word_text(fs_writer_t *w, const char *s, int *col)
{
    /* B-encoded words of at most 45 bytes (60 characters), cut between characters. */
    static const char k_b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int n = (int)strlen(s);
    int i = 0;
    while (i < n) {
        int take = 0;
        while (i + take < n) {
            int l = utf8_seq((const unsigned char *)s + i + take, n - i - take);
            if (l == 0)
                l = 1;
            if (take + l > 45)
                break;
            take += l;
        }
        if (i > 0) {
            fs_writer_puts(w, "\r\n ");
            *col = 1;
        }
        fs_writer_puts(w, "=?UTF-8?B?");
        const unsigned char *p = (const unsigned char *)s + i;
        for (int k = 0; k < take; k += 3) {
            uint32_t v = (uint32_t)p[k] << 16;
            if (k + 1 < take)
                v |= (uint32_t)p[k + 1] << 8;
            if (k + 2 < take)
                v |= p[k + 2];
            char q[4] = {k_b64[(v >> 18) & 63], k_b64[(v >> 12) & 63],
                         k + 1 < take ? k_b64[(v >> 6) & 63] : '=',
                         k + 2 < take ? k_b64[v & 63] : '='};
            fs_writer_put(w, q, 4);
        }
        fs_writer_puts(w, "?=");
        *col += 12 + (take + 2) / 3 * 4;
        i += take;
    }
}

static void put_unstructured(fs_writer_t *w, const char *field, const char *v)
{
    int col = (int)strlen(field) + 2;
    fs_writer_printf(w, "%s: ", field);
    if (has_8bit(v))
        put_encoded_word_text(w, v, &col);
    else
        fs_writer_puts(w, v);
    fs_writer_puts(w, "\r\n");
}

static bool needs_quotes(const char *s)
{
    for (; *s; s++)
        if (strchr("()<>[]:;@\\,.\"", *s))
            return true;
    return false;
}

/* An address list rewritten tidily: "Name <a@b>" each, folded after commas. Returns false
 * (and writes nothing) if it holds no address. */
static bool put_addr_list(fs_writer_t *w, const char *field, const char *list)
{
    if (!list || !*list)
        return false;
    const char *p = list;
    char name[96], email[96];
    int count = 0, col = 0;
    while (mime_addr_next(&p, name, (int)sizeof(name), email, (int)sizeof(email))) {
        if (!email[0])
            continue;
        int len = (int)strlen(name) + (int)strlen(email) + 5;
        if (count == 0) {
            fs_writer_printf(w, "%s: ", field);
            col = (int)strlen(field) + 2;
        } else if (col + len > 76) {
            fs_writer_puts(w, ",\r\n ");
            col = 1;
        } else {
            fs_writer_puts(w, ", ");
            col += 2;
        }
        if (name[0]) {
            if (has_8bit(name))
                put_encoded_word_text(w, name, &col);
            else if (needs_quotes(name)) {
                fs_writer_put(w, "\"", 1);
                for (const char *c = name; *c; c++) {
                    if (*c == '"' || *c == '\\')
                        fs_writer_put(w, "\\", 1);
                    fs_writer_put(w, c, 1);
                }
                fs_writer_put(w, "\"", 1);
            } else {
                fs_writer_puts(w, name);
            }
            fs_writer_printf(w, " <%s>", email);
        } else {
            fs_writer_puts(w, email);
        }
        col += len;
        count++;
    }
    if (count)
        fs_writer_puts(w, "\r\n");
    return count > 0;
}

/* One body line, quoted-printable encoded with soft breaks under 76 characters. */
static void put_qp_line(fs_writer_t *w, const char *s, int n)
{
    static const char hex[] = "0123456789ABCDEF";
    int col = 0;
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        bool enc = c >= 0x80 || c == '=' || ((c == ' ' || c == '\t') && i == n - 1);
        int need = enc ? 3 : 1;
        if (col + need > 75) {
            fs_writer_puts(w, "=\r\n");
            col = 0;
        }
        if (enc) {
            char t[3] = {'=', hex[c >> 4], hex[c & 15]};
            fs_writer_put(w, t, 3);
        } else {
            fs_writer_put(w, (const char *)&c, 1);
        }
        col += need;
    }
    fs_writer_puts(w, "\r\n");
}

static void put_body_line(fs_writer_t *w, const char *s, int n, bool qp)
{
    if (qp)
        put_qp_line(w, s, n);
    else {
        fs_writer_put(w, s, n);
        fs_writer_puts(w, "\r\n");
    }
}

/* Width in characters (UTF-8 continuation bytes don't count). */
static int chars(const char *s, int n)
{
    int c = 0;
    for (int i = 0; i < n; i++)
        if (((unsigned char)s[i] & 0xC0) != 0x80)
            c++;
    return c;
}

/* format=flowed: wraps a paragraph line at 72, keeping its quote marks on every piece. */
static void put_flowed(fs_writer_t *w, const char *s, int n, bool qp)
{
    while (n > 0 && s[n - 1] == ' ' && !(n == 3 && !memcmp(s, "-- ", 3)))
        n--; /* a trailing space would make it a soft break */
    if (n == 3 && !memcmp(s, "-- ", 3)) {
        put_body_line(w, s, n, qp);
        return;
    }
    int ql = 0;
    while (ql < n && s[ql] == '>')
        ql++;
    if (ql && ql < n && s[ql] == ' ')
        ql++;
    char line[160];
    const char *p = s + ql;
    int left = n - ql;
    bool first = true;
    do {
        int lp = 0;
        if (ql) {
            memcpy(line, s, (size_t)ql);
            lp = ql;
        }
        int room = 72 - ql;
        int take = left;
        if (chars(p, left) > room) {
            /* the last space within room characters */
            int c = 0, brk = -1, i = 0;
            for (; i < left && c < room; i++) {
                if (((unsigned char)p[i] & 0xC0) != 0x80)
                    c++;
                if (p[i] == ' ')
                    brk = i;
            }
            if (brk > 0) {
                take = brk + 1; /* the space stays at the line's end: a soft break */
            } else {
                /* one long word: let it run to the next space */
                int j = 0;
                while (j < left && p[j] != ' ')
                    j++;
                take = j < left ? j + 1 : left;
            }
        }
        if (take > (int)sizeof(line) - lp - 2)
            take = (int)sizeof(line) - lp - 2;
        /* space-stuffing (RFC 3676 4.4) */
        if (!ql &&
            (p[0] == ' ' || (left >= 5 && !memcmp(p, "From ", 5)) || (!first && p[0] == '>')))
            line[lp++] = ' ';
        memcpy(line + lp, p, (size_t)take);
        lp += take;
        put_body_line(w, line, lp, qp);
        p += take;
        left -= take;
        first = false;
    } while (left > 0);
}

void mime_write(fs_writer_t *w, const mime_out_t *o, char *id_out, int id_cap)
{
    char tmp[128];
    mime_format_date(o->date, o->offset_min, tmp, (int)sizeof(tmp));
    fs_writer_printf(w, "Date: %s\r\n", tmp);
    put_addr_list(w, "From", o->from);
    put_addr_list(w, "To", o->to);
    put_addr_list(w, "Cc", o->cc);
    put_addr_list(w, "Bcc", o->bcc);
    put_unstructured(w, "Subject", o->subject ? o->subject : "");
    /* Message-ID on the sender's domain */
    char name[96], email[96];
    const char *p = o->from ? o->from : "";
    const char *dom = "almanac.invalid";
    if (mime_addr_next(&p, name, (int)sizeof(name), email, (int)sizeof(email))) {
        const char *at = strrchr(email, '@');
        if (at && at[1])
            dom = at + 1;
    }
    char id[160];
    snprintf(id, sizeof(id), "<%08lx%08lx.%lld@%s>", (unsigned long)o->rand[0],
             (unsigned long)o->rand[1], (long long)o->date, dom);
    fs_writer_printf(w, "Message-ID: %s\r\n", id);
    if (id_out)
        snprintf(id_out, (size_t)id_cap, "%s", id);
    if (o->in_reply_to && *o->in_reply_to)
        fs_writer_printf(w, "In-Reply-To: %s\r\n", o->in_reply_to);
    if (o->references && *o->references) {
        /* folded between ids */
        fs_writer_puts(w, "References:");
        const char *r = o->references;
        int col = 11;
        while (*r) {
            while (*r == ' ' || *r == '\t')
                r++;
            const char *e = r;
            while (*e && *e != ' ' && *e != '\t')
                e++;
            if (e == r)
                break;
            if (col + (e - r) + 1 > 76 && col > 11) {
                fs_writer_puts(w, "\r\n");
                col = 0;
            }
            fs_writer_puts(w, " ");
            fs_writer_put(w, r, (int)(e - r));
            col += (int)(e - r) + 1;
            r = e;
        }
        fs_writer_puts(w, "\r\n");
    }
    bool qp = has_8bit(o->text);
    fs_writer_puts(w, "MIME-Version: 1.0\r\n"
                      "Content-Type: text/plain; charset=utf-8; format=flowed\r\n");
    fs_writer_printf(w, "Content-Transfer-Encoding: %s\r\n", qp ? "quoted-printable" : "7bit");
    fs_writer_puts(w, "User-Agent: Almanac Mail\r\n\r\n");
    const char *t = o->text ? o->text : "";
    while (*t) {
        const char *e = strchr(t, '\n');
        int n = e ? (int)(e - t) : (int)strlen(t);
        if (n > 0 && t[n - 1] == '\r')
            n--;
        put_flowed(w, t, n, qp);
        t += e ? (int)(e - t) + 1 : n;
    }
}

void mime_reply_subject(const char *subject, const char *prefix, char *out, int cap)
{
    while (*subject == ' ')
        subject++;
    bool fwd = ci_prefix(prefix, "fw");
    bool has =
        fwd ? (ci_prefix(subject, "fwd:") || ci_prefix(subject, "fw:")) : ci_prefix(subject, "re:");
    if (has)
        snprintf(out, (size_t)cap, "%s", subject);
    else
        snprintf(out, (size_t)cap, "%s%s", prefix, subject);
}
