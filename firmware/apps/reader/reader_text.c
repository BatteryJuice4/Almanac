#include "apps/reader/reader_text.h"

#include <string.h>

#define MAX_BYTES 200 /* raw bytes looked at for one line */

/* Accented Latin-1 letters U+00C0..U+00FF without the accent ('?' for the rest). */
static const char s_latin1[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTs"
                               "aaaaaaaceeeeiiiidnooooo/ouuuuyty";

const char *rt_char(const char *s, int n, int *used)
{
    static char one[2];
    unsigned char c = (unsigned char)s[0];
    *used = 1;
    if (c == '\t') {
        return " ";
    }
    if (c < 0x80) {
        one[0] = (char)c;
        one[1] = '\0';
        return one;
    }
    int len = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
    if (len > n) {
        len = n;
    }
    uint32_t cp = len == 2 ? c & 0x1f : len == 3 ? c & 0x0f : c & 0x07;
    for (int i = 1; i < len; i++) {
        unsigned char cc = (unsigned char)s[i];
        if ((cc & 0xc0) != 0x80) {
            len = i;
            cp = '?';
            break;
        }
        cp = cp << 6 | (cc & 0x3f);
    }
    *used = len;
    switch (cp) {
    case 0xa0: return " ";                        /* no-break space */
    case 0xab: case 0xbb: return "\"";            /* guillemets */
    case 0xa9: return "(c)";
    case 0xb0: return "o";                        /* degree */
    case 0xb7: case 0x2022: return "*";           /* bullets */
    case 0x2018: case 0x2019: case 0x201a: case 0x2032: return "'";
    case 0x201c: case 0x201d: case 0x201e: case 0x2033: return "\"";
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015:
    case 0x2212: return "-";
    case 0x2026: return "...";
    case 0x200b: case 0xfeff: return "";          /* zero width, byte order mark */
    default: break;
    }
    if (cp >= 0xc0 && cp <= 0xff) {
        one[0] = s_latin1[cp - 0xc0];
        one[1] = '\0';
        return one;
    }
    return "?";
}

/* ASCII for buf[pos .. end) (stops at '\n'): out, and for each out byte its raw offset. */
static int map_line(const char *buf, int pos, int end, char *out, int16_t *src, int cap)
{
    int k = 0;
    for (int i = pos; i < end && buf[i] != '\n' && k < cap - 4;) {
        if (buf[i] == '\r') {
            i++;
            continue;
        }
        int used;
        const char *a = rt_char(buf + i, end - i, &used);
        for (; *a; a++) {
            src[k] = (int16_t)(i - pos);
            out[k++] = *a;
        }
        i += used;
    }
    out[k] = '\0';
    return k;
}

bool rt_line(const ui_font_t *font, const ui_font_t *bold_font, const char *buf, int n, int pos,
             bool para, bool bold, bool more, int max_w, rt_line_t *out)
{
    if (pos >= n) {
        return false;
    }
    int start = pos;
    if (para) {
        bold = false;
        if (buf[pos] == '#') {
            while (pos < n && buf[pos] == '#') {
                pos++;
            }
            while (pos < n && buf[pos] == ' ') {
                pos++;
            }
            bold = true;
        }
    }
    int end = start + MAX_BYTES < n ? start + MAX_BYTES : n;
    const char *nl = memchr(buf + pos, '\n', (size_t)(end - pos));
    if (!nl && more && end == n) {
        return false; /* the line may run past what was read */
    }
    char text[MAX_BYTES + 4];
    int16_t src[MAX_BYTES + 4];
    int k = map_line(buf, pos, end, text, src, (int)sizeof(text));
    const ui_font_t *f = bold ? bold_font : font;
    int fit = ui_text_fit(f, text, max_w);
    int vis; /* ASCII bytes shown */
    int next;
    if (fit >= k) {
        vis = k;
        if (nl) {
            next = (int)(nl - buf) + 1;
        } else {
            next = end; /* MAX_BYTES of raw text fit: carry on from there */
        }
    } else {
        int brk = fit;
        while (brk > 0 && text[brk] != ' ') {
            brk--;
        }
        if (brk == 0) {
            brk = fit > 0 ? fit : 1; /* one long word: break it */
        }
        vis = brk;
        int skip = brk;
        while (skip < k && text[skip] == ' ') {
            skip++;
        }
        next = skip < k ? pos + src[skip] : (nl ? (int)(nl - buf) + 1 : end);
    }
    while (vis > 0 && text[vis - 1] == ' ') {
        vis--;
    }
    out->start = pos;
    out->len = vis > 0 ? (vis < k ? src[vis] : (nl ? (int)(nl - buf) : end) - pos) : 0;
    out->next = next > start ? next : start + 1;
    out->bold = bold;
    return true;
}

void rt_draw(const ui_font_t *f, int x, int y, const char *buf, const rt_line_t *l,
             ui_color_t c)
{
    char text[MAX_BYTES + 4];
    int16_t src[MAX_BYTES + 4];
    map_line(buf, l->start, l->start + l->len, text, src, (int)sizeof(text));
    ui_text_draw(f, x, y, text, c);
}
