#include "os/vtext.h"

#include "os/late.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"

#define FOLD_AT 75

static char up(char c)
{
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

static bool ieq_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (up(a[i]) != up(b[i])) {
            return false;
        }
        if (!a[i]) {
            return true;
        }
    }
    return true;
}

/* ---- Reader ---------------------------------------------------------------------------- */

int vt_open(vt_reader_t *r, const char *path, char *line, int cap)
{
    memset(r, 0, sizeof(*r));
    r->line = line;
    r->cap = cap;
    r->fd = late_open(path);
    if (r->fd < 0) {
        int err = r->fd;
        r->eof = true;
        return err;
    }
    return 0;
}

void vt_close(vt_reader_t *r)
{
    if (r->fd >= 0) {
        late_close(r->fd);
        r->fd = -1;
    }
    r->eof = true;
}

int vt_seek(vt_reader_t *r, uint32_t off)
{
    if (r->fd < 0) {
        return HAL_FS_EINVAL;
    }
    int32_t rc = late_seek(r->fd, off);
    if (rc < 0) {
        return (int)rc;
    }
    r->io_base = (uint32_t)rc;
    r->io_pos = r->io_len = 0;
    r->eof = false;
    return 0;
}

/* Next byte without consuming it; -1 at the end. */
static int peek(vt_reader_t *r)
{
    if (r->io_pos == r->io_len) {
        if (r->eof || r->fd < 0) {
            return -1;
        }
        r->io_base += (uint32_t)r->io_len;
        r->io_pos = 0;
        r->io_len = late_read(r->fd, r->io, sizeof(r->io));
        if (r->io_len <= 0) {
            r->io_len = 0;
            r->eof = true;
            return -1;
        }
    }
    return (unsigned char)r->io[r->io_pos];
}

static uint32_t tell(const vt_reader_t *r)
{
    return r->io_base + (uint32_t)r->io_pos;
}

static void split(vt_reader_t *r)
{
    char *s = r->line;
    r->name = s;
    r->params = s + strlen(s); /* "" */
    r->value = r->params;
    r->bad = false;
    char *p = s;
    while (*p && *p != ';' && *p != ':') {
        *p = up(*p);
        p++;
    }
    if (*p == ';') {
        *p++ = '\0';
        r->params = p;
        bool quoted = false;
        while (*p && (quoted || *p != ':')) {
            if (*p == '"') {
                quoted = !quoted;
            }
            p++;
        }
    }
    if (*p == ':') {
        *p++ = '\0';
        r->value = p;
    } else {
        r->bad = true;
    }
}

/* Adds k bytes to the line (n so far) without their CRs; the new length. */
static int put_run(vt_reader_t *r, int n, const char *p, int k)
{
    while (k > 0) {
        const char *cr = memchr(p, '\r', (size_t)k);
        int m = cr ? (int)(cr - p) : k;
        int take = m;
        if (take > r->cap - 1 - n) {
            take = r->cap - 1 - n;
            r->truncated = true;
        }
        memcpy(r->line + n, p, (size_t)take);
        n += take;
        m += cr != NULL;
        p += m;
        k -= m;
    }
    return n;
}

bool vt_next(vt_reader_t *r)
{
    for (;;) {
        if (peek(r) < 0) {
            return false;
        }
        r->start = tell(r);
        int n = 0;
        r->truncated = false;
        while (peek(r) >= 0) {
            /* What is in the buffer up to the line break, at once. */
            const char *p = r->io + r->io_pos;
            int left = r->io_len - r->io_pos;
            const char *nl = memchr(p, '\n', (size_t)left);
            int k = nl ? (int)(nl - p) : left;
            n = put_run(r, n, p, k);
            r->io_pos += k;
            if (nl) {
                r->io_pos++;
                int d = peek(r);
                if (d != ' ' && d != '\t') {
                    break;
                }
                r->io_pos++; /* folded: the line goes on */
            }
        }
        r->line[n] = '\0';
        r->end = tell(r);
        if (n == 0 && !r->truncated) {
            continue; /* blank line */
        }
        split(r);
        return true;
    }
}

bool vt_is_begin(const vt_reader_t *r, const char *what)
{
    return !r->truncated && !strcmp(r->name, "BEGIN") && ieq_n(r->value, what, strlen(what) + 1);
}

bool vt_is_end(const vt_reader_t *r, const char *what)
{
    return !r->truncated && !strcmp(r->name, "END") && ieq_n(r->value, what, strlen(what) + 1);
}

/* ---- Values ---------------------------------------------------------------------------- */

/* Walks "A=b;C="d;e";F" one parameter at a time. */
static const char *next_param(const char *p, const char **name, size_t *name_len,
                              const char **val, size_t *val_len)
{
    if (!*p) {
        return NULL;
    }
    *name = p;
    while (*p && *p != '=' && *p != ';') {
        p++;
    }
    *name_len = (size_t)(p - *name);
    *val = p;
    *val_len = 0;
    if (*p == '=') {
        p++;
        *val = p;
        bool quoted = false;
        while (*p && (quoted || *p != ';')) {
            if (*p == '"') {
                quoted = !quoted;
            }
            p++;
        }
        *val_len = (size_t)(p - *val);
    }
    return *p == ';' ? p + 1 : p;
}

static void copy_unquoted(const char *v, size_t n, char *out, int cap)
{
    int k = 0;
    for (size_t i = 0; i < n && k < cap - 1; i++) {
        if (v[i] != '"') {
            out[k++] = v[i];
        }
    }
    out[k] = '\0';
}

bool vt_param(const char *params, const char *key, char *out, int cap)
{
    const char *name, *val;
    size_t nl, vl;
    const char *p = params;
    size_t kl = strlen(key);
    while ((p = next_param(p, &name, &nl, &val, &vl)) != NULL) {
        if (nl == kl && ieq_n(name, key, kl) && val != name + nl) {
            copy_unquoted(val, vl, out, cap);
            return true;
        }
    }
    return false;
}

static bool list_has(const char *v, size_t n, const char *token)
{
    size_t tl = strlen(token);
    size_t i = 0;
    while (i <= n) {
        size_t j = i;
        while (j < n && v[j] != ',') {
            j++;
        }
        size_t a = i, b = j;
        while (a < b && v[a] == '"') {
            a++;
        }
        while (b > a && v[b - 1] == '"') {
            b--;
        }
        if (b - a == tl && ieq_n(v + a, token, tl)) {
            return true;
        }
        i = j + 1;
    }
    return false;
}

bool vt_has_type(const char *params, const char *token)
{
    const char *name, *val;
    size_t nl, vl;
    const char *p = params;
    while ((p = next_param(p, &name, &nl, &val, &vl)) != NULL) {
        if (val == name + nl) {
            /* Bare parameter (vCard 2.1: TEL;WORK;VOICE:...). */
            if (list_has(name, nl, token)) {
                return true;
            }
        } else if (nl == 4 && ieq_n(name, "TYPE", 4) && list_has(val, vl, token)) {
            return true;
        }
    }
    return false;
}

static int unescape_n(const char *in, size_t n, char *out, int cap)
{
    int k = 0;
    for (size_t i = 0; i < n; i++) {
        char c = in[i];
        if (c == '\\' && i + 1 < n) {
            char d = in[++i];
            c = (d == 'n' || d == 'N') ? '\n' : d;
        }
        if (k >= cap - 1) {
            out[k] = '\0';
            return -1;
        }
        out[k++] = c;
    }
    out[k] = '\0';
    return k;
}

int vt_unescape(const char *in, char *out, int cap)
{
    return unescape_n(in, strlen(in), out, cap);
}

int vt_component(const char *value, int index, char *out, int cap)
{
    const char *p = value;
    for (int i = 0; i < index; i++) {
        while (*p && *p != ';') {
            if (*p == '\\' && p[1]) {
                p++;
            }
            p++;
        }
        if (!*p) {
            out[0] = '\0';
            return 0;
        }
        p++;
    }
    const char *e = p;
    while (*e && *e != ';') {
        if (*e == '\\' && e[1]) {
            e++;
        }
        e++;
    }
    return unescape_n(p, (size_t)(e - p), out, cap);
}

/* ---- Writer ---------------------------------------------------------------------------- */

static void out_byte(vt_out_t *o, char c)
{
    /* Fold before a character that would not fit, never inside a UTF-8 sequence. */
    unsigned char b = (unsigned char)c;
    int len = b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1;
    if ((b & 0xC0) != 0x80 && o->col + len > FOLD_AT) {
        fs_writer_put(o->w, "\r\n ", 3);
        o->col = 1;
    }
    fs_writer_put(o->w, &c, 1);
    o->col++;
}

void vt_begin(vt_out_t *o, fs_writer_t *w, const char *name)
{
    o->w = w;
    o->col = 0;
    vt_raw(o, name);
    out_byte(o, ':');
}

void vt_raw(vt_out_t *o, const char *s)
{
    while (*s) {
        out_byte(o, *s++);
    }
}

void vt_text(vt_out_t *o, const char *s)
{
    for (; *s; s++) {
        char c = *s;
        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            out_byte(o, '\\');
            out_byte(o, 'n');
            continue;
        }
        if (c == '\\' || c == ';' || c == ',') {
            /* Keep the pair on one line so the escape is never split by a fold. */
            if (o->col >= FOLD_AT - 1) {
                fs_writer_put(o->w, "\r\n ", 3);
                o->col = 1;
            }
            out_byte(o, '\\');
        }
        out_byte(o, c);
    }
}

void vt_end(vt_out_t *o)
{
    fs_writer_put(o->w, "\r\n", 2);
    o->col = 0;
}

void vt_put_raw(fs_writer_t *w, const char *name, const char *value)
{
    vt_out_t o;
    vt_begin(&o, w, name);
    vt_raw(&o, value);
    vt_end(&o);
}

void vt_put_text(fs_writer_t *w, const char *name, const char *text)
{
    vt_out_t o;
    vt_begin(&o, w, name);
    vt_text(&o, text);
    vt_end(&o);
}

/* ---- Copier ---------------------------------------------------------------------------- */

int vt_copy_open(vt_copy_t *c, const char *path)
{
    c->pos = 0;
    c->buf = NULL;
    c->cap = 0;
    c->fd = late_open(path);
    return c->fd < 0 ? c->fd : 0;
}

int vt_copy(vt_copy_t *c, fs_writer_t *w, uint32_t off, uint32_t len)
{
    char small[128], *buf = c->buf ? c->buf : small;
    uint32_t cap = c->buf ? (uint32_t)c->cap : sizeof(small);
    char last = '\n';
    if (c->fd < 0) {
        return HAL_FS_EIO;
    }
    if (late_copy(w, c->fd, off, len)) {
        c->pos = UINT32_MAX; /* not where the file is any more */
        return w->err;
    }
    if (off != c->pos) {
        int32_t at = late_seek(c->fd, off);
        if (at != (int32_t)off) {
            return HAL_FS_EIO;
        }
        c->pos = off;
    }
    while (len > 0) {
        uint32_t k = len < cap ? len : cap;
        int n = late_read(c->fd, buf, (int)k);
        if (n <= 0) {
            return HAL_FS_EIO;
        }
        fs_writer_put(w, buf, n);
        c->pos += (uint32_t)n;
        len -= (uint32_t)n;
        last = buf[n - 1];
    }
    if (last != '\n') {
        fs_writer_put(w, "\r\n", 2); /* the file's last line had no line break */
    }
    return w->err;
}

void vt_copy_close(vt_copy_t *c)
{
    if (c->fd >= 0) {
        late_close(c->fd);
        c->fd = -1;
    }
}

bool vt_line_crlf(const vt_reader_t *r)
{
    if (r->end < r->start + 2) {
        return true;
    }
    uint32_t k = r->end - 2; /* the byte before the final LF */
    if (k < r->io_base || k >= r->io_base + (uint32_t)r->io_len) {
        return true; /* no longer buffered: CRLF, as the formats require */
    }
    return r->io[k - r->io_base] == '\r';
}
