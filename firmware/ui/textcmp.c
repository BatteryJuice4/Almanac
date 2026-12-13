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

#define NEEDLE_MAX 48 /* folded letters of what is searched for, kept ready */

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

static uint32_t ascii_lower(unsigned char c)
{
    return c >= 'A' && c <= 'Z' ? c + 32u : c;
}

/* Whether the folded needle (wn code points) is at the start of it's text. */
static bool match_here(fold_it_t *h, const uint32_t *w, int wn)
{
    for (int i = 0; i < wn; i++) {
        /* (ASCII, nearly always: without decoding) */
        unsigned char c = h->pend || h->i >= h->n ? 0x80 : (unsigned char)h->s[h->i];
        if (c < 0x80) {
            if (ascii_lower(c) != w[i]) {
                return false;
            }
            h->i++;
        } else if (it_next(h) != w[i]) {
            return false;
        }
    }
    return true;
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
    /* The needle folded once; its part beyond `want` (a very long one) as it is met. */
    uint32_t want[NEEDLE_MAX];
    int wn = 0;
    fold_it_t w;
    it_init(&w, needle, -1);
    while (wn < NEEDLE_MAX && (want[wn] = it_next(&w)) != 0) {
        wn++;
    }
    for (int start = 0; start < hn;) {
        unsigned char c = (unsigned char)hay[start];
        if (c < 0x80 && wn > 0 && ascii_lower(c) != want[0]) {
            start++; /* most places: not its first letter */
            continue;
        }
        fold_it_t h;
        it_init(&h, hay + start, hn - start);
        if (match_here(&h, want, wn)) {
            fold_it_t rest = w;
            uint32_t next = 0;
            while (wn == NEEDLE_MAX && (next = it_next(&rest)) != 0 && it_next(&h) == next) {
            }
            if (!next) {
                if (at) {
                    *at = start;
                }
                if (len) {
                    *len = h.i; /* through the last character it took (whole) */
                }
                return true;
            }
        }
        start = c < 0x80 ? start + 1 : utf8_next(hay, start, hn);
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
    /* ASCII as far as it goes: all three levels in one pass. */
    int by_case = 0;
    for (int i = 0;; i++) {
        unsigned char p = (unsigned char)a[i], q = (unsigned char)b[i];
        if ((p | q) >= 0x80) {
            break;
        }
        uint32_t x = ascii_lower(p), y = ascii_lower(q);
        if (x != y) {
            return x < y ? -1 : 1;
        }
        if (!by_case && p != q) {
            by_case = p == x ? -1 : 1; /* the same letter: lower case first */
        }
        if (!p) {
            return by_case;
        }
    }
    for (int level = 0; level < 3; level++) {
        int c = cmp_level(a, b, level);
        if (c) {
            return c;
        }
    }
    return strcmp(a, b); /* bad bytes */
}
