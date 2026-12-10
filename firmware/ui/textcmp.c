#include "ui/textcmp.h"

#include <string.h>

#include "ui/font.h"
#include "ui/utf8.h"

int ui_char_fold(uint32_t cp, uint32_t out[2])
{
    if (cp >= 0x300 && cp <= 0x36F) {
        return 0; /* a combining mark: its letter is what counts */
    }
    if (cp < 0x80) {
        out[0] = utf8_lower(cp);
        return 1;
    }
    uint32_t low = utf8_lower(cp);
    switch (low) {
    case 0xDF: /* ß */
        out[0] = out[1] = 's';
        return 2;
    case 0xE6: /* æ */
        out[0] = 'a', out[1] = 'e';
        return 2;
    case 0x153: /* œ */
        out[0] = 'o', out[1] = 'e';
        return 2;
    case 0x133: /* ĳ */
        out[0] = 'i', out[1] = 'j';
        return 2;
    case 0x3C2: /* final sigma */
        out[0] = 0x3C3;
        return 1;
    case 0xA0: /* no-break space */
        out[0] = ' ';
        return 1;
    default:
        break;
    }
    uint32_t b = ui_char_base(low);
    out[0] = utf8_lower(b);
    return 1;
}

/* Folded code points of a string, one at a time. */
typedef struct {
    const char *s;
    int i, n;      /* position, length in bytes */
    uint32_t pend; /* the second of a two-letter fold */
} fold_it_t;

static void it_init(fold_it_t *it, const char *s, int n)
{
    it->s = s;
    it->i = 0;
    it->n = n < 0 ? (int)strlen(s) : n;
    it->pend = 0;
}

/* The next folded code point, or 0 at the end. */
static uint32_t it_next(fold_it_t *it)
{
    if (it->pend) {
        uint32_t c = it->pend;
        it->pend = 0;
        return c;
    }
    while (it->i < it->n) {
        int len;
        uint32_t cp = utf8_decode(it->s + it->i, it->n - it->i, &len);
        it->i += len ? len : 1;
        uint32_t f[2];
        int k = ui_char_fold(cp, f);
        if (k == 0) {
            continue;
        }
        if (k == 2) {
            it->pend = f[1];
        }
        return f[0];
    }
    return 0;
}

bool ui_str_find_n(const char *hay, int n, const char *needle, int *at, int *len)
{
    int hn = n < 0 ? (int)strlen(hay) : n;
    if (!*needle) {
        if (at) {
            *at = 0;
        }
        if (len) {
            *len = 0;
        }
        return true;
    }
    for (int start = 0; start < hn; start = utf8_next(hay, start, hn)) {
        fold_it_t h, w;
        it_init(&h, hay + start, hn - start);
        it_init(&w, needle, -1);
        for (;;) {
            uint32_t want = it_next(&w);
            if (!want) {
                if (at) {
                    *at = start;
                }
                if (len) {
                    *len = h.i; /* through the last character it took (whole) */
                }
                return true;
            }
            if (it_next(&h) != want) {
                break;
            }
        }
    }
    return false;
}

bool ui_str_find(const char *hay, const char *needle, int *at, int *len)
{
    return ui_str_find_n(hay, -1, needle, at, len);
}

bool ui_str_starts(const char *s, const char *prefix, int *len)
{
    fold_it_t a, p;
    it_init(&a, s, -1);
    it_init(&p, prefix, -1);
    for (;;) {
        uint32_t want = it_next(&p);
        if (!want) {
            if (len) {
                *len = a.i;
            }
            return true;
        }
        if (it_next(&a) != want) {
            return false;
        }
    }
}

/* Plain code points through a mapping: 0 = folded, 1 = lower case (accents count),
 * 2 = as they are (case counts). */
static int cmp_level(const char *a, const char *b, int level)
{
    if (level == 0) {
        fold_it_t x, y;
        it_init(&x, a, -1);
        it_init(&y, b, -1);
        for (;;) {
            uint32_t p = it_next(&x), q = it_next(&y);
            if (p != q) {
                return p < q ? -1 : 1;
            }
            if (!p) {
                return 0;
            }
        }
    }
    int i = 0, j = 0;
    for (;;) {
        int la, lb;
        uint32_t p = utf8_decode(a + i, -1, &la), q = utf8_decode(b + j, -1, &lb);
        if (level == 1) {
            p = utf8_lower(p);
            q = utf8_lower(q);
        }
        if (p != q) {
            if (level == 2 && utf8_lower(p) == utf8_lower(q)) {
                return p == utf8_lower(p) ? -1 : 1; /* the same letter: lower case first */
            }
            return p < q ? -1 : 1;
        }
        if (!p) {
            return 0;
        }
        i += la;
        j += lb;
    }
}

int ui_str_collate(const char *a, const char *b)
{
    for (int level = 0; level < 3; level++) {
        int c = cmp_level(a, b, level);
        if (c) {
            return c;
        }
    }
    return strcmp(a, b); /* bad bytes */
}
