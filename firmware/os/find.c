#include "os/find.h"

#include "os/late.h"

#include <string.h>

#include "hal.h"
#include "ui/textcmp.h"

static const find_source_t *s_src[FIND_SOURCES];
static int s_n;

void find_register(const find_source_t *src)
{
    if (s_n < FIND_SOURCES) {
        s_src[s_n++] = src;
    }
}

int find_source_count(void)
{
    return s_n;
}

const find_source_t *find_source(int i)
{
    return i >= 0 && i < s_n ? s_src[i] : 0;
}

bool find_match(const char *h, const char *n)
{
    if (!h || !n || !*n) {
        return false;
    }
    return ui_str_find(h, n, NULL, NULL); /* "cafe" finds "Café" */
}

/* ---- Which records are worth reading ---- */

void find_scan_start(find_scan_t *f, const char *path, char *buf, int cap)
{
    memset(f, 0, sizeof(*f));
    f->buf = buf;
    f->cap = cap;
    f->fd = buf ? late_open(path) : -1;
}

void find_scan_open(find_scan_t *f, const char *path, const char *text, char *buf, int cap)
{
    /* These are written with a \ before them: not worth looking for here. */
    bool plain = text[0] && !strpbrk(text, ",;\\\r\n\t");
    find_scan_start(f, path, plain ? buf : NULL, cap);
    f->text = text;
}

void find_scan_close(find_scan_t *f)
{
    if (f->fd >= 0) {
        late_close(f->fd);
    }
    f->fd = -1;
}

const char *find_scan_text(find_scan_t *f, uint32_t off, uint32_t len, int *got)
{
    if (f->fd < 0 || len > (uint32_t)f->cap) {
        return NULL;
    }
    if (off < f->base || off + len > f->base + (uint32_t)f->len) {
        f->base = off;
        f->len = late_seek(f->fd, off) == (int32_t)off ? late_read(f->fd, f->buf, f->cap) : 0;
        if (f->len < (int)len) {
            find_scan_close(f); /* it cannot be read: the caller finds out */
            return NULL;
        }
    }
    /* Its text as the fields have it: folded lines joined, no CR. */
    char *p = f->buf + (off - f->base);
    int n = 0;
    for (uint32_t i = 0; i < len;) {
        /* (up to the next line's end at once) */
        const char *nl = memchr(p + i, '\n', len - i);
        uint32_t end = nl ? (uint32_t)(nl - p) : len;
        uint32_t k = end - i;
        if (k && p[end - 1] == '\r') {
            k--;
        }
        if (n != (int)i) {
            memmove(p + n, p + i, k);
        }
        n += (int)k;
        i = end + 1;
        if (nl && i < len && (p[i] == ' ' || p[i] == '\t')) {
            i++;
        } else if (nl) {
            p[n++] = '\n';
        }
    }
    if (memchr(p, '\r', (size_t)n)) {
        return NULL; /* (the fields leave these out) */
    }
    memset(p + n, '\n', len - (uint32_t)n); /* asked again, the same answer */
    *got = n;
    return p;
}

bool find_scan(find_scan_t *f, uint32_t off, uint32_t len)
{
    int n = 0;
    const char *p = find_scan_text(f, off, len, &n);
    if (!p) {
        return true;
    }
    /* An escaped character other than the usual ones could hide a match. */
    for (const char *q = p, *e = p + n; (q = memchr(q, '\\', (size_t)(e - q))) != NULL; q += 2) {
        if (q + 2 > e || !memchr("nN,;\\", q[1], 5)) {
            return true;
        }
    }
    return ui_str_find_n(p, n, f->text, NULL, NULL);
}
