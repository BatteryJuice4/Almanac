#include "ui/utf8.h"

uint32_t utf8_decode(const char *s, int n, int *len)
{
    int dummy;
    if (!len) {
        len = &dummy;
    }
    const unsigned char *u = (const unsigned char *)s;
    if (n == 0 || !u[0]) {
        *len = 0;
        return 0;
    }
    unsigned c = u[0];
    *len = 1;
    if (c < 0x80) {
        return c;
    }
    int need;
    uint32_t cp, min;
    if (c >= 0xC2 && c <= 0xDF) {
        need = 1, cp = c & 0x1F, min = 0x80;
    } else if (c >= 0xE0 && c <= 0xEF) {
        need = 2, cp = c & 0x0F, min = 0x800;
    } else if (c >= 0xF0 && c <= 0xF4) {
        need = 3, cp = c & 0x07, min = 0x10000;
    } else {
        return UTF8_BAD;
    }
    for (int i = 1; i <= need; i++) {
        if ((n >= 0 && i >= n) || (u[i] & 0xC0) != 0x80) {
            return UTF8_BAD; /* cut off (a NUL is not a continuation byte either) */
        }
        cp = cp << 6 | (u[i] & 0x3F);
    }
    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        return UTF8_BAD;
    }
    *len = need + 1;
    return cp;
}

int utf8_encode(uint32_t cp, char out[4])
{
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        cp = UTF8_BAD;
    }
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | cp >> 6);
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | cp >> 12);
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | cp >> 18);
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

int utf8_next(const char *s, int i, int n)
{
    int len;
    utf8_decode(s + i, n < 0 ? -1 : n - i, &len);
    return i + len;
}

int utf8_prev(const char *s, int i)
{
    if (i <= 0) {
        return 0;
    }
    /* Back over up to 3 continuation bytes, then check that the lead byte really covers
     * them; if not, the last byte stands alone (as a bad character). */
    int j = i - 1;
    while (j > 0 && i - j < 4 && utf8_is_cont(s[j])) {
        j--;
    }
    int len;
    utf8_decode(s + j, i - j, &len);
    return j + len == i ? j : i - 1;
}

int utf8_clip(const char *s, int n)
{
    if (n <= 0) {
        return 0;
    }
    /* The lead byte of the last character that starts before n, and the length it
     * announces; only bytes before n are read. */
    int j = n - 1;
    while (j > 0 && n - j < 4 && utf8_is_cont(s[j])) {
        j--;
    }
    unsigned c = (unsigned char)s[j];
    int want = c >= 0xF0 && c <= 0xF4   ? 4
               : c >= 0xE0 && c <= 0xEF ? 3
               : c >= 0xC2 && c <= 0xDF ? 2
                                        : 1;
    return want > n - j ? j : n; /* a character cut short is dropped whole */
}

int utf8_count(const char *s, int n)
{
    int c = 0;
    for (int i = 0; n < 0 ? s[i] : i < n; c++) {
        int len;
        utf8_decode(s + i, n < 0 ? -1 : n - i, &len);
        i += len ? len : 1;
    }
    return c;
}
