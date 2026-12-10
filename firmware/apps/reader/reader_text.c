#include "apps/reader/reader_text.h"

#include <string.h>

#include "ui/font.h"
#include "ui/utf8.h"

#define MAX_BYTES 200 /* raw bytes looked at for one line */

const char *rt_char(const char *s, int n, int *used)
{
    static char one[5];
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
    int len;
    uint32_t cp = utf8_decode(s, n, &len);
    *used = len > 0 ? len : 1;
    if (cp == UTF8_BAD && !(len == 3 && (unsigned char)s[0] == 0xEF)) {
        return "?"; /* broken bytes (a real U+FFFD is kept) */
    }
    switch (cp) {
    case 0x200b: case 0x200c: case 0x200d: case 0xfeff: return ""; /* zero width, BOM */
    case 0x2011: return "-";                                      /* no-break hyphen */
    default: break;
    }
    /* Kept as it is when a font draws it or its letter without accents (docs/unicode.md);
     * the rest, such as emoji, as '?'. */
    if (ui_font_has(&ui_font_std, cp) || ui_char_base(cp) != cp) {
        memcpy(one, s, (size_t)len);
        one[len] = '\0';
        return one;
    }
    return "?";
}

/* What is shown for buf[pos .. end) (stops at '\n'): out, and for each out byte its raw offset. */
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
    int vis; /* bytes shown */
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
            brk = fit > 0 ? fit : utf8_next(text, 0, k); /* one long word: break it */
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
