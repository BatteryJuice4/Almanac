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

static bool word_byte(char c)
{
    unsigned char u = (unsigned char)c;
    return (u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || u >= 0x80;
}

static bool blank(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\0';
}

/* Whether the mark of `len` bytes ('*', '_' or "**") at buf[i] opens or closes emphasis there. */
static bool mark_opens(const char *buf, int lo, int i, int len, int end)
{
    char before = i > lo ? buf[i - 1] : ' ', after = i + len < end ? buf[i + len] : ' ';
    if (blank(after) || after == buf[i]) {
        return false;
    }
    return buf[i] == '*' || !word_byte(before);
}

static bool mark_closes(const char *buf, int lo, int i, int len, int end)
{
    char before = i > lo ? buf[i - 1] : ' ', after = i + len < end ? buf[i + len] : ' ';
    if (blank(before) || before == buf[i]) {
        return false;
    }
    return buf[i] == '*' || !word_byte(after);
}

/* What is shown for buf[pos .. end) (stops at '\n'): out, for each out byte its raw offset
 * and (sty, if not NULL) its RT_EM_* state. `*emph` (RT_PLAIN: no marks) carries the state
 * in and out; marks are judged by buf's text from `lo` to `hi` (hi >= end). */
static int map_line_em(const char *buf, int lo, int pos, int end, int hi, char *out,
                       int16_t *src, uint8_t *sty, int cap, int *emph)
{
    int k = 0, em = *emph;
    for (int i = pos; i < end && buf[i] != '\n' && k < cap - 4;) {
        if (buf[i] == '\r') {
            i++;
            continue;
        }
        if (em >= 0) {
            char c = buf[i];
            if (c == '\\' && i + 1 < end && strchr("\\*_`#[]", buf[i + 1]) && buf[i + 1]) {
                src[k] = (int16_t)(i - pos);
                if (sty) {
                    sty[k] = (uint8_t)em;
                }
                out[k++] = buf[i + 1];
                i += 2;
                continue;
            }
            if (c == '*' || c == '_') {
                int len = c == '*' && i + 1 < hi && buf[i + 1] == '*' ? 2 : 1;
                int bit = len == 2 ? RT_EM_BOLD : RT_EM_ITAL;
                if ((em & bit) && mark_closes(buf, lo, i, len, hi)) {
                    em &= ~bit;
                    i += len;
                    continue;
                }
                if (!(em & bit) && mark_opens(buf, lo, i, len, hi)) {
                    em |= bit;
                    i += len;
                    continue;
                }
            }
        }
        int used;
        const char *a = rt_char(buf + i, end - i, &used);
        for (; *a; a++) {
            src[k] = (int16_t)(i - pos);
            if (sty) {
                sty[k] = (uint8_t)(em < 0 ? 0 : em);
            }
            out[k++] = *a;
        }
        i += used;
    }
    out[k] = '\0';
    *emph = em;
    return k;
}

/* Bytes of text (styles sty) that fit in max_w pixels. */
static int fit_styled(const ui_font_t *f, const ui_font_t *bf, const char *text, const uint8_t *sty,
                      int k, int max_w)
{
    int w = 0;
    for (int i = 0; i < k;) {
        int len;
        uint32_t cp = utf8_decode(text + i, k - i, &len);
        len = len > 0 ? len : 1;
        const ui_font_t *g = (sty[i] & RT_EM_BOLD) ? bf : f;
        const ui_glyph_t *gl = ui_font_glyph(g, cp);
        int a = gl ? gl->advance : 0;
        if (w + (gl ? gl->width : 0) > max_w) {
            return i;
        }
        w += a;
        i += len;
    }
    return k;
}

bool rt_line(const ui_font_t *font, const ui_font_t *bold_font, const char *buf, int n, int pos,
             bool para, bool bold, bool more, int max_w, rt_line_t *out)
{
    return rt_line_marks(font, bold_font, buf, n, pos, para, bold, RT_PLAIN, more, max_w, out);
}

bool rt_line_marks(const ui_font_t *font, const ui_font_t *bold_font, const char *buf, int n,
                   int pos, bool para, bool bold, int emph, bool more, int max_w, rt_line_t *out)
{
    if (pos >= n) {
        return false;
    }
    int start = pos;
    if (para) {
        bold = false;
        emph = emph < 0 ? RT_PLAIN : 0;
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
    uint8_t sty[MAX_BYTES + 4];
    int em = emph;
    int k = map_line_em(buf, start, pos, end, end, text, src, sty, (int)sizeof(text), &em);
    const ui_font_t *f = bold ? bold_font : font;
    int fit = emph < 0 ? ui_text_fit(f, text, max_w) : fit_styled(f, bold_font, text, sty, k, max_w);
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
        int brk = ui_text_break(text, fit);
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
    out->emph = (int8_t)emph;
    out->emph_next = (int8_t)emph;
    if (emph >= 0) { /* the state where the next line starts */
        int e = emph, stop = out->next < end ? out->next : end;
        map_line_em(buf, start, pos, stop, end, text, src, NULL, (int)sizeof(text), &e);
        out->emph_next = (int8_t)e;
    }
    return true;
}

bool rt_span(const ui_font_t *f, const ui_font_t *bold_font, const char *buf, const rt_line_t *l,
             int from, int to, int *x0, int *x1)
{
    char text[MAX_BYTES + 4];
    int16_t src[MAX_BYTES + 4];
    uint8_t sty[MAX_BYTES + 4];
    int em = l->emph;
    int k = map_line_em(buf, l->start, l->start, l->start + l->len, l->start + l->len, text, src,
                        sty, (int)sizeof(text), &em);
    int x = 0, a = -1, b = -1;
    for (int i = 0; i < k;) {
        int len;
        uint32_t cp = utf8_decode(text + i, k - i, &len);
        len = len > 0 ? len : 1;
        const ui_font_t *g = (l->emph >= 0 && (sty[i] & RT_EM_BOLD)) ? bold_font : f;
        const ui_glyph_t *gl = ui_font_glyph(g, cp);
        int adv = gl ? gl->advance : 0;
        int at = l->start + src[i];
        if (at >= from && at < to) {
            if (a < 0) {
                a = x;
            }
            b = x + adv;
        }
        x += adv;
        i += len;
    }
    if (a < 0) {
        return false;
    }
    *x0 = a;
    *x1 = b;
    return true;
}

void rt_draw(const ui_font_t *f, const ui_font_t *bold_font, int x, int y, const char *buf,
             const rt_line_t *l, ui_color_t c)
{
    char text[MAX_BYTES + 4];
    int16_t src[MAX_BYTES + 4];
    uint8_t sty[MAX_BYTES + 4];
    int em = l->emph;
    int k = map_line_em(buf, l->start, l->start, l->start + l->len, l->start + l->len, text, src,
                        sty, (int)sizeof(text), &em);
    if (l->emph < 0) {
        ui_text_draw(f, x, y, text, c);
        return;
    }
    for (int i = 0; i < k;) {
        int len;
        uint32_t cp = utf8_decode(text + i, k - i, &len);
        len = len > 0 ? len : 1;
        const ui_font_t *g = (sty[i] & RT_EM_BOLD) ? bold_font : f;
        const ui_glyph_t *gl = ui_font_glyph(g, cp);
        if (gl && (sty[i] & RT_EM_ITAL)) {
            ui_glyph_draw_slant(g, gl, x, y, c);
        } else if (gl) {
            ui_glyph_draw(g, gl, x, y, c);
        }
        x += gl ? gl->advance : 0;
        i += len;
    }
}
