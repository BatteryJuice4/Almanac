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

/* ---- Letter case (Latin, Greek, Cyrillic) ---------------------------------------------- */

/* Ranges where upper and lower case alternate: the even code point is the capital (odd
 * when `odd_upper`). */
typedef struct {
    uint16_t first, last;
    bool odd_upper;
} case_pairs_t;

static const case_pairs_t k_pairs[] = {
    {0x0100, 0x012F, false}, {0x0132, 0x0137, false}, {0x0139, 0x0148, true},
    {0x014A, 0x0177, false}, {0x0179, 0x017E, true},  {0x01DE, 0x01EF, false},
    {0x01F8, 0x021F, false}, {0x0222, 0x0233, false}, {0x03D8, 0x03EF, false},
    {0x0460, 0x0481, false}, {0x048A, 0x04BF, false}, {0x04C1, 0x04CE, true},
    {0x04D0, 0x052F, false}, {0x1E00, 0x1E95, false}, {0x1EA0, 0x1EFF, false},
};

static const case_pairs_t *pair_range(uint32_t cp)
{
    for (unsigned i = 0; i < sizeof(k_pairs) / sizeof(k_pairs[0]); i++) {
        if (cp >= k_pairs[i].first && cp <= k_pairs[i].last) {
            return &k_pairs[i];
        }
    }
    return 0;
}

/* Single pairs that follow no rule: {capital, small}. */
static const uint16_t k_odd[][2] = {
    {0x0178, 0x00FF}, /* Ÿ ÿ */
    {0x0386, 0x03AC}, {0x0388, 0x03AD}, {0x0389, 0x03AE}, {0x038A, 0x03AF},
    {0x038C, 0x03CC}, {0x038E, 0x03CD}, {0x038F, 0x03CE}, /* Greek with tonos */
    {0x04C0, 0x04CF}, /* Ӏ ӏ */
    {0x0191, 0x0192}, /* Ƒ ƒ */
};

uint32_t utf8_lower(uint32_t cp)
{
    if (cp < 0x80) {
        return cp >= 'A' && cp <= 'Z' ? cp + 32 : cp;
    }
    if ((cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) || (cp >= 0x391 && cp <= 0x3AB && cp != 0x3A2) ||
        (cp >= 0x410 && cp <= 0x42F)) {
        return cp + 0x20;
    }
    if (cp >= 0x400 && cp <= 0x40F) {
        return cp + 0x50;
    }
    if (cp == 0x130) {
        return 'i'; /* İ: the general rule, not Turkish */
    }
    if (cp == 0x1E9E) {
        return 0xDF; /* ẞ */
    }
    const case_pairs_t *r = pair_range(cp);
    if (r) {
        bool upper = (cp & 1) == (r->odd_upper ? 1u : 0u);
        return upper ? cp + 1 : cp;
    }
    for (unsigned i = 0; i < sizeof(k_odd) / sizeof(k_odd[0]); i++) {
        if (cp == k_odd[i][0]) {
            return k_odd[i][1];
        }
    }
    return cp;
}

uint32_t utf8_upper(uint32_t cp)
{
    if (cp < 0x80) {
        return cp >= 'a' && cp <= 'z' ? cp - 32 : cp;
    }
    if ((cp >= 0xE0 && cp <= 0xFE && cp != 0xF7) || (cp >= 0x3B1 && cp <= 0x3CB && cp != 0x3C2) ||
        (cp >= 0x430 && cp <= 0x44F)) {
        return cp - 0x20;
    }
    if (cp >= 0x450 && cp <= 0x45F) {
        return cp - 0x50;
    }
    switch (cp) {
    case 0x131: /* ı */
        return 'I';
    case 0x17F: /* ſ */
        return 'S';
    case 0x3C2: /* final sigma */
        return 0x3A3;
    case 0xB5: /* micro sign: Greek mu */
        return 0x39C;
    default:
        break;
    }
    const case_pairs_t *r = pair_range(cp);
    if (r) {
        bool upper = (cp & 1) == (r->odd_upper ? 1u : 0u);
        return upper ? cp : cp - 1;
    }
    for (unsigned i = 0; i < sizeof(k_odd) / sizeof(k_odd[0]); i++) {
        if (cp == k_odd[i][1]) {
            return k_odd[i][0];
        }
    }
    return cp;
}

bool utf8_is_letter(uint32_t cp)
{
    if (cp < 0x80) {
        return (cp | 32) >= 'a' && (cp | 32) <= 'z';
    }
    return (cp >= 0xC0 && cp <= 0x24F && cp != 0xD7 && cp != 0xF7) || cp == 0xAA || cp == 0xBA ||
           cp == 0xB5 || (cp >= 0x370 && cp <= 0x3FF && cp != 0x37E && cp != 0x387) ||
           (cp >= 0x400 && cp <= 0x52F && !(cp >= 0x482 && cp <= 0x489)) ||
           (cp >= 0x1E00 && cp <= 0x1EFF);
}
