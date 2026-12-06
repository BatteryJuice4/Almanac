/*
 * qr.c — scanned codes' text (qr.h, docs/qr.md).
 */
#include "os/qr.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

static bool starts(const char *s, int n, const char *prefix)
{
    int k = (int)strlen(prefix);
    return n >= k && !strncasecmp(s, prefix, (size_t)k);
}

/* Is `word` somewhere in s[0..n), case-insensitive? */
static bool contains(const char *s, int n, const char *word)
{
    int k = (int)strlen(word);
    for (int i = 0; i + k <= n; i++)
        if (!strncasecmp(s + i, word, (size_t)k))
            return true;
    return false;
}

qr_kind_t qr_classify(const char *s, int n)
{
    while (n > 0 && (*s == ' ' || *s == '\r' || *s == '\n' || *s == '\t')) {
        s++;
        n--;
    }
    if (starts(s, n, "WIFI:"))
        return QR_WIFI;
    if (starts(s, n, "MECARD:"))
        return QR_MECARD;
    if (starts(s, n, "BEGIN:VCARD"))
        return QR_VCARD;
    if (starts(s, n, "BEGIN:VCALENDAR"))
        return contains(s, n, "BEGIN:VTODO") && !contains(s, n, "BEGIN:VEVENT") ? QR_TODO
                                                                               : QR_EVENT;
    if (starts(s, n, "BEGIN:VEVENT"))
        return QR_EVENT;
    if (starts(s, n, "BEGIN:VTODO"))
        return QR_TODO;
    if (starts(s, n, "http://") || starts(s, n, "https://"))
        return QR_LINK;
    if (starts(s, n, "tel:") || starts(s, n, "mailto:") || starts(s, n, "SMSTO:") ||
        starts(s, n, "geo:"))
        return QR_DETAIL;
    if (starts(s, n, "ALMANAC:"))
        return QR_ALMANAC;
    return QR_TEXT;
}

/* ---- WIFI: and MECARD: fields: KEY:value; with \ escapes ---- */

typedef struct {
    const char *s;
    int n, pos;
} fields_t;

/* The next "KEY:value" field: key (up to 15 chars) and the unescaped value. False at the
 * end (";;" or the end of the text). Values too long for cap fail (*toolong set). */
static bool next_field(fields_t *f, char *key, char *val, int cap, bool *toolong)
{
    while (f->pos < f->n && (f->s[f->pos] == ';' || f->s[f->pos] == '\r' || f->s[f->pos] == '\n'))
        f->pos++;
    if (f->pos >= f->n)
        return false;
    int k = 0;
    while (f->pos < f->n && f->s[f->pos] != ':' && f->s[f->pos] != ';') {
        if (k < 15)
            key[k++] = f->s[f->pos];
        f->pos++;
    }
    key[k] = '\0';
    if (f->pos >= f->n || f->s[f->pos] != ':') {
        val[0] = '\0';
        return true; /* a key with no value */
    }
    f->pos++;
    int v = 0;
    while (f->pos < f->n && f->s[f->pos] != ';') {
        char c = f->s[f->pos++];
        if (c == '\\') {
            if (f->pos >= f->n)
                break; /* a lone escape at the very end */
            c = f->s[f->pos++];
        }
        if (v < cap - 1)
            val[v++] = c;
        else
            *toolong = true;
    }
    val[v] = '\0';
    return true;
}

bool qr_parse_wifi(const char *s, int n, qr_wifi_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!starts(s, n, "WIFI:") || n > QR_TEXT_MAX)
        return false;
    fields_t f = {s + 5, n - 5, 0};
    char key[16], val[128];
    bool toolong = false;
    snprintf(out->sec, sizeof(out->sec), "nopass");
    while (next_field(&f, key, val, sizeof(val), &toolong)) {
        if (!strcasecmp(key, "S")) {
            if (strlen(val) >= sizeof(out->ssid))
                return false;
            memcpy(out->ssid, val, strlen(val) + 1); /* fits: checked above */
        } else if (!strcasecmp(key, "P")) {
            if (strlen(val) >= sizeof(out->pass))
                return false;
            memcpy(out->pass, val, strlen(val) + 1);
        } else if (!strcasecmp(key, "T")) {
            snprintf(out->sec, sizeof(out->sec), "%.7s", val[0] ? val : "nopass");
        } else if (!strcasecmp(key, "H")) {
            out->hidden = !strcasecmp(val, "true");
        }
    }
    return !toolong && out->ssid[0];
}

/* Appends a vCard value with its special characters escaped (RFC 6350 3.4). */
static void vput(char *out, int cap, int *k, const char *s)
{
    for (; *s && *k < cap - 1; s++) {
        if ((*s == ',' || *s == ';' || *s == '\\') && *k < cap - 2)
            out[(*k)++] = '\\';
        out[(*k)++] = *s == '\n' ? ' ' : *s;
    }
}

static void lput(char *out, int cap, int *k, const char *s)
{
    while (*s && *k < cap - 1)
        out[(*k)++] = *s++;
}

int qr_mecard_to_vcard(const char *s, int n, char *out, int cap)
{
    if (!starts(s, n, "MECARD:") || n > QR_TEXT_MAX || cap < 64)
        return -1;
    fields_t f = {s + 7, n - 7, 0};
    char key[16], val[256];
    bool toolong = false, named = false;
    int k = 0;
    lput(out, cap, &k, "BEGIN:VCARD\r\nVERSION:3.0\r\n");
    while (next_field(&f, key, val, sizeof(val), &toolong)) {
        if (!val[0])
            continue;
        if (!strcasecmp(key, "N")) {
            char *comma = strchr(val, ',');
            const char *last = val, *first = "";
            if (comma) {
                *comma = '\0';
                first = comma + 1;
            }
            lput(out, cap, &k, "N:");
            vput(out, cap, &k, last);
            lput(out, cap, &k, ";");
            vput(out, cap, &k, first);
            lput(out, cap, &k, ";;;\r\nFN:");
            vput(out, cap, &k, first);
            if (first[0] && last[0])
                lput(out, cap, &k, " ");
            vput(out, cap, &k, last);
            lput(out, cap, &k, "\r\n");
            named = true;
        } else if (!strcasecmp(key, "TEL")) {
            lput(out, cap, &k, "TEL:");
            vput(out, cap, &k, val);
            lput(out, cap, &k, "\r\n");
        } else if (!strcasecmp(key, "EMAIL")) {
            lput(out, cap, &k, "EMAIL:");
            vput(out, cap, &k, val);
            lput(out, cap, &k, "\r\n");
        } else if (!strcasecmp(key, "URL")) {
            lput(out, cap, &k, "URL:");
            vput(out, cap, &k, val);
            lput(out, cap, &k, "\r\n");
        } else if (!strcasecmp(key, "NOTE")) {
            lput(out, cap, &k, "NOTE:");
            vput(out, cap, &k, val);
            lput(out, cap, &k, "\r\n");
        } else if (!strcasecmp(key, "ADR")) {
            /* MECARD's address is one comma-separated line: kept as the street part */
            lput(out, cap, &k, "ADR:;;");
            vput(out, cap, &k, val);
            lput(out, cap, &k, ";;;;\r\n");
        }
    }
    lput(out, cap, &k, "END:VCARD\r\n");
    if (!named || toolong || k >= cap - 1)
        return -1;
    out[k] = '\0';
    return k;
}

/* ---- ALMANAC: ---- */

static bool alnum(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
}

int qr_alm_field(const qr_alm_t *a, const char *key, char *out, int cap)
{
    int kn = (int)strlen(key);
    const char *h = a->header;
    int n = a->header_n;
    for (int i = 0; i < n;) {
        /* a field runs to the next unescaped ';' */
        int start = i;
        while (i < n && h[i] != ';') {
            if (h[i] == '\\')
                i++;
            i++;
        }
        int end = i < n ? i : n;
        i++;
        const char *eq = memchr(h + start, '=', (size_t)(end - start));
        if (!eq || (int)(eq - h - start) != kn || strncmp(h + start, key, (size_t)kn))
            continue;
        int k = 0, len = 0; /* len: the whole value's length, even past cap */
        for (const char *p = eq + 1; p < h + end; p++) {
            char c = *p;
            if (c == '\\') {
                if (p + 1 >= h + end)
                    break;
                c = *++p;
                if (c == 'n')
                    c = '\n';
            }
            if (k < cap - 1)
                out[k++] = c;
            len++;
        }
        out[k] = '\0';
        return len;
    }
    return -1;
}

int qr_parse_almanac(const char *s, int n, qr_alm_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!starts(s, n, "ALMANAC:") || n > QR_TEXT_MAX)
        return QR_EBAD;
    int i = 8, v = 0, digits = 0;
    while (i < n && s[i] >= '0' && s[i] <= '9' && digits < 4) {
        v = v * 10 + (s[i++] - '0');
        digits++;
    }
    if (!digits || v < 1)
        return QR_EBAD;
    out->version = v;
    if (v > 1)
        return QR_ENEWER;
    int line_end = i;
    while (line_end < n && s[line_end] != '\n')
        line_end++;
    int hend = line_end > i && s[line_end - 1] == '\r' ? line_end - 1 : line_end;
    if (i < hend && s[i] == ';')
        i++;
    else if (i != hend)
        return QR_EBAD; /* "ALMANAC:12x" */
    if (hend - i >= QR_HEADER_MAX)
        return QR_EBAD;
    memcpy(out->header, s + i, (size_t)(hend - i));
    out->header_n = hend - i;
    out->body = line_end < n ? s + line_end + 1 : s + n;
    out->body_n = line_end < n ? n - line_end - 1 : 0;

    if (qr_alm_field(out, "OPEN", out->open, sizeof(out->open)) <= 0)
        return QR_EBAD;
    qr_alm_field(out, "KIND", out->kind, sizeof(out->kind));
    qr_alm_field(out, "TITLE", out->title, sizeof(out->title));
    out->part = out->parts = 1;
    char part[16];
    if (qr_alm_field(out, "PART", part, sizeof(part)) >= 0) {
        int p = 0, t = 0;
        char extra;
        if (sscanf(part, "%d/%d%c", &p, &t, &extra) != 2 || p < 1 || t < p || t > QR_PARTS_MAX)
            return QR_EBAD;
        int idn = qr_alm_field(out, "ID", out->id, sizeof(out->id));
        if (idn < 1 || idn > 8)
            return QR_EBAD;
        for (int k = 0; k < idn; k++)
            if (!alnum(out->id[k]))
                return QR_EBAD;
        out->part = p;
        out->parts = t;
    }
    return QR_OK;
}

/* ---- Joining ---- */

void qr_join_init(qr_join_t *j, char *buf)
{
    memset(j, 0, sizeof(*j));
    j->buf = buf;
}

int qr_join_count(const qr_join_t *j)
{
    int c = 0;
    for (uint32_t h = j->have; h; h &= h - 1)
        c++;
    return c;
}

int qr_join_add(qr_join_t *j, const qr_alm_t *a)
{
    int rc = QR_JOIN_MORE;
    if (j->have && (strcmp(a->id, j->first.id) || a->parts != j->first.parts ||
                    strcmp(a->open, j->first.open))) {
        char *buf = j->buf;
        qr_join_init(j, buf);
        rc = QR_JOIN_AGAIN;
    }
    if (!j->have)
        j->first = *a;
    uint32_t bit = 1u << (a->part - 1);
    if (!(j->have & bit)) {
        if (j->used + a->body_n > QR_JOINED_MAX) {
            char *buf = j->buf;
            qr_join_init(j, buf);
            return QR_EBIG;
        }
        memcpy(j->buf + j->used, a->body, (size_t)a->body_n);
        j->off[a->part - 1] = (uint16_t)j->used;
        j->len[a->part - 1] = (uint16_t)a->body_n;
        j->used += a->body_n;
        j->have |= bit;
    }
    if (j->have == (a->parts >= 32 ? 0xFFFFFFFFu : (1u << a->parts) - 1u))
        return QR_JOIN_DONE;
    return rc;
}

int qr_join_body(const qr_join_t *j, char *out, int cap)
{
    int k = 0;
    for (int p = 0; p < j->first.parts; p++) {
        int n = j->len[p];
        if (k + n > cap - 1)
            n = cap - 1 - k;
        memcpy(out + k, j->buf + j->off[p], (size_t)n);
        k += n;
    }
    out[k] = '\0';
    return k;
}
