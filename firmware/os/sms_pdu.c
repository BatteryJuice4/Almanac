#include "os/sms_pdu.h"

#include <string.h>

#include "os/dt.h"

/* TS 23.038 6.2.1: the default alphabet, as Unicode. 0x1B is the escape to the
 * extension table. */
static const uint16_t GSM7[128] = {
    0x0040, 0x00A3, 0x0024, 0x00A5, 0x00E8, 0x00E9, 0x00F9, 0x00EC, 0x00F2, 0x00C7, 0x000A, 0x00D8,
    0x00F8, 0x000D, 0x00C5, 0x00E5, 0x0394, 0x005F, 0x03A6, 0x0393, 0x039B, 0x03A9, 0x03A0, 0x03A8,
    0x03A3, 0x0398, 0x039E, 0x001B, 0x00C6, 0x00E6, 0x00DF, 0x00C9, 0x0020, 0x0021, 0x0022, 0x0023,
    0x00A4, 0x0025, 0x0026, 0x0027, 0x0028, 0x0029, 0x002A, 0x002B, 0x002C, 0x002D, 0x002E, 0x002F,
    0x0030, 0x0031, 0x0032, 0x0033, 0x0034, 0x0035, 0x0036, 0x0037, 0x0038, 0x0039, 0x003A, 0x003B,
    0x003C, 0x003D, 0x003E, 0x003F, 0x00A1, 0x0041, 0x0042, 0x0043, 0x0044, 0x0045, 0x0046, 0x0047,
    0x0048, 0x0049, 0x004A, 0x004B, 0x004C, 0x004D, 0x004E, 0x004F, 0x0050, 0x0051, 0x0052, 0x0053,
    0x0054, 0x0055, 0x0056, 0x0057, 0x0058, 0x0059, 0x005A, 0x00C4, 0x00D6, 0x00D1, 0x00DC, 0x00A7,
    0x00BF, 0x0061, 0x0062, 0x0063, 0x0064, 0x0065, 0x0066, 0x0067, 0x0068, 0x0069, 0x006A, 0x006B,
    0x006C, 0x006D, 0x006E, 0x006F, 0x0070, 0x0071, 0x0072, 0x0073, 0x0074, 0x0075, 0x0076, 0x0077,
    0x0078, 0x0079, 0x007A, 0x00E4, 0x00F6, 0x00F1, 0x00FC, 0x00E0,
};

/* TS 23.038 6.2.1.1: the extension table (after 0x1B). */
static const struct {
    uint8_t code;
    uint16_t uni;
} GSM7_EXT[] = {{0x0A, 0x000C}, {0x14, 0x005E}, {0x28, 0x007B}, {0x29, 0x007D}, {0x2F, 0x005C},
                {0x3C, 0x005B}, {0x3D, 0x007E}, {0x3E, 0x005D}, {0x40, 0x007C}, {0x65, 0x20AC}};
#define EXT_N (int)(sizeof(GSM7_EXT) / sizeof(GSM7_EXT[0]))

/* ---- UTF-8 ---- */

/* The next code point of s (advancing it), or -1 if it is not valid UTF-8. */
static int32_t utf8_next(const char **s)
{
    const uint8_t *p = (const uint8_t *)*s;
    int32_t c;
    int n;
    if (p[0] < 0x80) {
        c = p[0];
        n = 1;
    } else if ((p[0] & 0xE0) == 0xC0) {
        c = p[0] & 0x1F;
        n = 2;
    } else if ((p[0] & 0xF0) == 0xE0) {
        c = p[0] & 0x0F;
        n = 3;
    } else if ((p[0] & 0xF8) == 0xF0) {
        c = p[0] & 0x07;
        n = 4;
    } else {
        return -1;
    }
    for (int i = 1; i < n; i++) {
        if ((p[i] & 0xC0) != 0x80) {
            return -1;
        }
        c = c << 6 | (p[i] & 0x3F);
    }
    *s += n;
    return c;
}

static int utf8_put(int32_t c, char *out, int at, int cap)
{
    char b[4];
    int n;
    if (c < 0x80) {
        b[0] = (char)c;
        n = 1;
    } else if (c < 0x800) {
        b[0] = (char)(0xC0 | c >> 6);
        b[1] = (char)(0x80 | (c & 0x3F));
        n = 2;
    } else if (c < 0x10000) {
        b[0] = (char)(0xE0 | c >> 12);
        b[1] = (char)(0x80 | (c >> 6 & 0x3F));
        b[2] = (char)(0x80 | (c & 0x3F));
        n = 3;
    } else {
        b[0] = (char)(0xF0 | c >> 18);
        b[1] = (char)(0x80 | (c >> 12 & 0x3F));
        b[2] = (char)(0x80 | (c >> 6 & 0x3F));
        b[3] = (char)(0x80 | (c & 0x3F));
        n = 4;
    }
    if (at + n >= cap) {
        return at; /* full: dropped */
    }
    memcpy(out + at, b, (size_t)n);
    return at + n;
}

/* The GSM septets for a code point: 1 (code in *a), 2 (escape, then *a), 0 if none. */
static int gsm7_of(int32_t c, uint8_t *a)
{
    for (int i = 0; i < 128; i++) {
        if (GSM7[i] == c && i != 0x1B) {
            *a = (uint8_t)i;
            return 1;
        }
    }
    for (int i = 0; i < EXT_N; i++) {
        if (GSM7_EXT[i].uni == c) {
            *a = GSM7_EXT[i].code;
            return 2;
        }
    }
    return 0;
}

/* ---- Splitting ---- */

/* Chooses the alphabet, then counts units (septets or UTF-16 units) and fills a table
 * of where each part starts. Returns the parts, or 0. */
static int split(const char *text, sms_alphabet_t *alpha, const char **starts, int *left)
{
    sms_alphabet_t a = SMS_GSM7;
    for (const char *s = text; *s;) {
        int32_t c = utf8_next(&s);
        uint8_t g;
        if (c < 0) {
            return 0;
        }
        if (!gsm7_of(c, &g)) {
            a = SMS_UCS2;
        }
    }
    int single = a == SMS_GSM7 ? 160 : 70, per = a == SMS_GSM7 ? 153 : 67;
    *alpha = a;
    if (starts) {
        starts[0] = text;
    }
    /* count again in the chosen alphabet, splitting where a part is full (a character
     * is never cut in two) */
    int total = 0;
    for (const char *s = text; *s;) {
        int32_t c = utf8_next(&s);
        uint8_t g;
        total += a == SMS_GSM7 ? gsm7_of(c, &g) : (c >= 0x10000 ? 2 : 1);
    }
    if (total <= single) {
        *left = single - total;
        return 1;
    }
    int parts = 1, used = 0;
    for (const char *s = text; *s;) {
        const char *at = s;
        int32_t c = utf8_next(&s);
        uint8_t g;
        int n = a == SMS_GSM7 ? gsm7_of(c, &g) : (c >= 0x10000 ? 2 : 1);
        if (used + n > per) {
            if (++parts > SMS_PARTS_MAX) {
                return 0;
            }
            if (starts) {
                starts[parts - 1] = at;
            }
            used = 0;
        }
        used += n;
    }
    *left = per - used;
    return parts;
}

int sms_parts(const char *text, sms_alphabet_t *alpha, int *left)
{
    sms_alphabet_t a;
    int l = 0;
    int n = split(text, &a, NULL, &l);
    if (alpha) {
        *alpha = a;
    }
    if (left) {
        *left = l;
    }
    return n;
}

/* ---- Numbered pieces ---- */

/* How many bytes of text fit after a label of lab characters (GSM, like "(1/3) "): packed as
 * split() packs parts, in GSM if those characters are all GSM, else in UCS-2. */
static int fit(const char *text, int lab, int max_bytes)
{
    int best = 0;
    for (int ucs = 0; ucs < 2; ucs++) {
        int per = ucs ? 67 : 153, single = ucs ? 70 : 160;
        int parts = 1, used = lab, total = lab, k = 0, k_one = 0;
        const char *s = text;
        while (*s) {
            int32_t c = utf8_next(&s);
            uint8_t g;
            if (c < 0) {
                return 0;
            }
            int n = ucs ? (c >= 0x10000 ? 2 : 1) : gsm7_of(c, &g);
            if (n == 0 || (int)(s - text) > max_bytes) {
                break; /* not GSM: this way ends here */
            }
            total += n;
            if (total <= single) {
                k_one = (int)(s - text); /* still one text of single units */
            }
            if (used + n > per) {
                if (++parts > SMS_PARTS_MAX) {
                    break;
                }
                used = 0;
            }
            used += n;
            k = (int)(s - text);
        }
        k = k > k_one ? k : k_one;
        best = k > best ? k : best;
    }
    if (text[best] && best > 0) { /* end after a space when one is in the last third */
        for (int j = best; j > best * 2 / 3; j--) {
            if (text[j - 1] == ' ' || text[j - 1] == '\n') {
                return j;
            }
        }
    }
    return best;
}

static int digits(int n)
{
    return n >= 10 ? 2 : 1;
}

/* Walks the pieces numbered out of n: the i-th's start and length, or the count when i is 0. */
static int walk(const char *text, int max_bytes, int n, int want, int *start, int *len)
{
    int at = 0, i = 0;
    while (text[at]) {
        if (++i > SMS_PIECES_MAX) {
            return 0;
        }
        int lab = 4 + digits(i) + digits(n); /* "(i/n) " */
        int k = fit(text + at, lab, max_bytes - lab);
        if (k <= 0) {
            return 0;
        }
        if (i == want) {
            *start = at;
            *len = k;
            return i;
        }
        at += k;
        while (text[at] == ' ' || text[at] == '\n') {
            at++;
        }
    }
    return want ? 0 : i;
}

int sms_pieces(const char *text, int max_bytes)
{
    int n = 1;
    for (int tries = 0; tries < 4; tries++) { /* the labels' width depends on the count */
        int got = walk(text, max_bytes, n, 0, NULL, NULL);
        if (got == 0 || got == n) {
            return got;
        }
        n = got;
    }
    return 0;
}

bool sms_piece(const char *text, int max_bytes, int n, int i, int *start, int *len)
{
    return i >= 1 && i <= n && walk(text, max_bytes, n, i, start, len) == i;
}

/* ---- Numbers ---- */

void sms_number_clean(const char *in, char *out, int cap)
{
    int n = 0;
    for (const char *p = in; *p && n < cap - 1; p++) {
        if ((*p >= '0' && *p <= '9') || (*p == '+' && n == 0) || *p == '*' || *p == '#') {
            out[n++] = *p;
        }
    }
    out[n] = '\0';
}

bool sms_number_same(const char *a, const char *b)
{
    char x[SMS_NUM_MAX], y[SMS_NUM_MAX];
    sms_number_clean(a, x, sizeof(x));
    sms_number_clean(b, y, sizeof(y));
    int lx = (int)strlen(x), ly = (int)strlen(y);
    if (lx == 0 || ly == 0) {
        return !strcmp(a, b); /* names ("Bank") */
    }
    int k = lx < ly ? lx : ly;
    k = k < 9 ? k : 9;
    if (k < 9 && lx != ly) {
        return false; /* short codes must match exactly */
    }
    return !strcmp(x + lx - k, y + ly - k);
}

/* ---- Bytes ---- */

typedef struct {
    uint8_t b[(SMS_PDU_HEX_MAX - 1) / 2];
    int n;
} buf_t;

static void put(buf_t *o, uint8_t v)
{
    if (o->n < (int)sizeof(o->b)) {
        o->b[o->n++] = v;
    }
}

/* An address: length in digits, type, semi-octets (TS 23.040 9.1.2.5). */
static bool put_address(buf_t *o, const char *number)
{
    char d[SMS_NUM_MAX];
    sms_number_clean(number, d, sizeof(d));
    bool intl = d[0] == '+';
    const char *digits = d + intl;
    int n = (int)strlen(digits);
    if (n == 0 || n > 20) {
        return false;
    }
    put(o, (uint8_t)n);
    put(o, intl ? 0x91 : 0x81);
    for (int i = 0; i < n; i += 2) {
        uint8_t lo = (uint8_t)(digits[i] == '*' ? 0xA : digits[i] == '#' ? 0xB : digits[i] - '0');
        uint8_t hi = 0xF;
        if (i + 1 < n) {
            hi = (uint8_t)(digits[i + 1] == '*'   ? 0xA
                           : digits[i + 1] == '#' ? 0xB
                                                  : digits[i + 1] - '0');
        }
        put(o, (uint8_t)(hi << 4 | lo));
    }
    return true;
}

/* Septets packed 7 into 8 bytes, starting fill bits in (TS 23.038 6.1.2.1.1). */
static void pack7(buf_t *o, const uint8_t *sept, int n, int fill)
{
    uint32_t acc = 0;
    int bits = fill;
    for (int i = 0; i < n; i++) {
        acc |= (uint32_t)sept[i] << bits;
        bits += 7;
        while (bits >= 8) {
            put(o, (uint8_t)acc);
            acc >>= 8;
            bits -= 8;
        }
    }
    if (bits > 0) {
        put(o, (uint8_t)acc);
    }
}

static const char HEX[] = "0123456789ABCDEF";

static int to_hex(const buf_t *o, char *hex, int cap)
{
    if (2 * o->n + 1 > cap) {
        return 0;
    }
    for (int i = 0; i < o->n; i++) {
        hex[2 * i] = HEX[o->b[i] >> 4];
        hex[2 * i + 1] = HEX[o->b[i] & 15];
    }
    hex[2 * o->n] = '\0';
    return 2 * o->n;
}

/* The user data of one part: its UDL and bytes, with a concatenation header if split. */
static bool put_user_data(buf_t *o, const char *text, int part, uint8_t ref, uint8_t *first)
{
    const char *starts[SMS_PARTS_MAX];
    sms_alphabet_t a;
    int left;
    int parts = split(text, &a, starts, &left);
    if (parts == 0 || part < 1 || part > parts) {
        return false;
    }
    const char *s = starts[part - 1], *end = part < parts ? starts[part] : text + strlen(text);
    uint8_t udh[6] = {5, 0x00, 3, ref, (uint8_t)parts, (uint8_t)part};
    bool multi = parts > 1;
    if (multi) {
        *first |= 0x40; /* UDHI */
    }
    if (a == SMS_GSM7) {
        uint8_t sept[160];
        int n = 0;
        while (s < end) {
            int32_t c = utf8_next(&s);
            uint8_t g = 0; /* every character fits: split() chose GSM 7-bit */
            if (gsm7_of(c, &g) == 2) {
                sept[n++] = 0x1B;
            }
            sept[n++] = g;
        }
        int hdr_sept = multi ? 7 : 0; /* 6 header bytes + 1 fill bit = 7 septets */
        put(o, (uint8_t)(n + hdr_sept));
        if (multi) {
            for (int i = 0; i < 6; i++) {
                put(o, udh[i]);
            }
        }
        pack7(o, sept, n, multi ? 1 : 0);
    } else {
        uint8_t u[140];
        int n = 0;
        while (s < end) {
            int32_t c = utf8_next(&s);
            if (c >= 0x10000) { /* a surrogate pair */
                int32_t v = c - 0x10000;
                int32_t hi = 0xD800 | v >> 10, lo = 0xDC00 | (v & 0x3FF);
                u[n++] = (uint8_t)(hi >> 8);
                u[n++] = (uint8_t)hi;
                u[n++] = (uint8_t)(lo >> 8);
                u[n++] = (uint8_t)lo;
            } else {
                u[n++] = (uint8_t)(c >> 8);
                u[n++] = (uint8_t)c;
            }
        }
        put(o, (uint8_t)(n + (multi ? 6 : 0)));
        if (multi) {
            for (int i = 0; i < 6; i++) {
                put(o, udh[i]);
            }
        }
        for (int i = 0; i < n; i++) {
            put(o, u[i]);
        }
    }
    return true;
}

int sms_encode_submit(const char *number, const char *text, int part, uint8_t ref, char *hex,
                      int cap, int *tpdu_len)
{
    buf_t o = {.n = 0};
    put(&o, 0x00); /* the SIM's service centre */
    put(&o, 0x01); /* SMS-SUBMIT, no validity period (UDHI added below if split) */
    int first_at = 1;
    put(&o, 0x00); /* message reference: the modem sets it */
    if (!put_address(&o, number)) {
        return 0;
    }
    put(&o, 0x00); /* PID */
    sms_alphabet_t a;
    int left;
    if (!sms_parts(text, &a, &left)) {
        return 0;
    }
    put(&o, a == SMS_GSM7 ? 0x00 : 0x08); /* DCS */
    uint8_t first = 0x01;
    if (!put_user_data(&o, text, part, ref, &first)) {
        return 0;
    }
    o.b[first_at] = first;
    if (o.n >= (int)sizeof(o.b)) {
        return 0;
    }
    if (tpdu_len) {
        *tpdu_len = o.n - 1;
    }
    return to_hex(&o, hex, cap);
}

/* ---- Decoding ---- */

static int hexval(char c)
{
    return c >= '0' && c <= '9'   ? c - '0'
           : c >= 'A' && c <= 'F' ? c - 'A' + 10
           : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                  : -1;
}

static int bcd(uint8_t v) /* a swapped semi-octet pair as a number */
{
    return (v & 15) * 10 + (v >> 4);
}

/* Septet i of packed data starting fill bits in. */
static uint8_t septet(const uint8_t *p, int i, int fill)
{
    int bit = fill + 7 * i;
    int byte = bit / 8, sh = bit % 8;
    unsigned v = p[byte] >> sh;
    if (sh > 1) {
        v |= (unsigned)p[byte + 1] << (8 - sh);
    }
    return (uint8_t)(v & 0x7F);
}

static int decode7(const uint8_t *p, int n, int fill, char *out, int cap)
{
    int at = 0;
    for (int i = 0; i < n; i++) {
        uint8_t s = septet(p, i, fill);
        int32_t c = GSM7[s];
        if (s == 0x1B && i + 1 < n) {
            uint8_t e = septet(p, ++i, fill);
            c = 0x20; /* an unknown extension shows as a space (TS 23.038) */
            for (int k = 0; k < EXT_N; k++) {
                if (GSM7_EXT[k].code == e) {
                    c = GSM7_EXT[k].uni;
                }
            }
        }
        at = utf8_put(c, out, at, cap);
    }
    out[at] = '\0';
    return at;
}

/* Hex to bytes; the count, or -1. */
static int unhex(const char *hex, uint8_t *b, int cap)
{
    int n = 0;
    for (const char *p = hex; p[0] && p[1] && n < cap; p += 2) {
        int hi = hexval(p[0]), lo = hexval(p[1]);
        if (hi < 0 || lo < 0) {
            return -1;
        }
        b[n++] = (uint8_t)(hi << 4 | lo);
    }
    return n;
}

/* An address field at b[*i] into out (digits with "+", or a name). False if short. */
static bool get_address(const uint8_t *b, int n, int *i, char *out, int cap)
{
    if (*i + 2 > n) {
        return false;
    }
    int digits = b[*i], alen = (digits + 1) / 2;
    uint8_t toa = b[*i + 1];
    *i += 2;
    if (*i + alen > n) {
        return false;
    }
    if ((toa & 0x70) == 0x50) { /* alphanumeric: a name in 7-bit */
        decode7(b + *i, digits * 4 / 7, 0, out, cap);
    } else {
        int k = 0;
        if ((toa & 0x70) == 0x10) {
            out[k++] = '+';
        }
        for (int d = 0; d < digits && k < cap - 1; d++) {
            uint8_t v = d % 2 ? b[*i + d / 2] >> 4 : b[*i + d / 2] & 15;
            out[k++] = v < 10 ? (char)('0' + v) : v == 0xA ? '*' : v == 0xB ? '#' : '?';
        }
        out[k] = '\0';
    }
    *i += alen;
    return true;
}

/* The user data (its length byte at ud[-1] = udl) into out's text and part fields. */
static bool get_user_data(uint8_t first, uint8_t dcs, int udl, const uint8_t *ud, int ud_bytes,
                          sms_deliver_t *out)
{
    int alpha = 0; /* 0 = 7-bit, 1 = 8-bit, 2 = UCS-2 */
    if ((dcs & 0xC0) == 0x00) {
        alpha = dcs >> 2 & 3;
    } else if ((dcs & 0xF0) == 0xF0) {
        alpha = dcs & 0x04 ? 1 : 0;
    } else if ((dcs & 0xF0) == 0xE0) {
        alpha = 2;
    }
    int hdr = 0; /* bytes of user data header, with its length byte */
    if (first & 0x40) {
        if (ud_bytes < 1) {
            return false;
        }
        hdr = 1 + ud[0];
        for (int k = 1; k + 1 < hdr && k + 1 < ud_bytes;) {
            uint8_t iei = ud[k], l = ud[k + 1];
            if (iei == 0x00 && l == 3 && k + 4 < ud_bytes) {
                out->ref = ud[k + 2];
                out->total = ud[k + 3];
                out->seq = ud[k + 4];
            } else if (iei == 0x08 && l == 4 && k + 5 < ud_bytes) {
                out->ref = (uint16_t)(ud[k + 2] << 8 | ud[k + 3]);
                out->total = ud[k + 4];
                out->seq = ud[k + 5];
            } else if (iei == 0x01 && l == 2 && k + 3 < ud_bytes && (ud[k + 2] & 0x7F) == 0) {
                out->voicemail = ud[k + 3]; /* TS 23.040 9.2.3.24.2: how many */
                out->discard = !(ud[k + 2] & 0x80);
            }
            k += 2 + l;
        }
        if (out->total == 0 || out->seq == 0 || out->seq > out->total) {
            out->total = out->seq = 1;
        }
    }
    if (alpha == 0) {
        int skip = (hdr * 8 + 6) / 7; /* septets the header takes */
        int fill = skip * 7 - hdr * 8;
        int count = udl - skip;
        if (count < 0 || hdr + (count * 7 + fill + 7) / 8 > ud_bytes) {
            return false;
        }
        decode7(ud + hdr, count, fill, out->text, sizeof(out->text));
    } else if (alpha == 2) {
        int at = 0;
        for (int k = hdr; k + 1 < udl && k + 1 < ud_bytes; k += 2) {
            int32_t c = ud[k] << 8 | ud[k + 1];
            if (c >= 0xD800 && c < 0xDC00 && k + 3 < udl && k + 3 < ud_bytes) {
                int32_t lo = ud[k + 2] << 8 | ud[k + 3];
                c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
                k += 2;
            }
            at = utf8_put(c, out->text, at, sizeof(out->text));
        }
        out->text[at] = '\0';
    } else { /* 8-bit data: shown as Latin-1 */
        int at = 0;
        for (int k = hdr; k < udl && k < ud_bytes; k++) {
            at = utf8_put(ud[k], out->text, at, sizeof(out->text));
        }
        out->text[at] = '\0';
    }
    return true;
}

bool sms_decode_deliver(const char *hex, sms_deliver_t *out)
{
    uint8_t b[(SMS_PDU_HEX_MAX - 1) / 2];
    memset(out, 0, sizeof(*out));
    out->total = out->seq = 1;
    int n = unhex(hex, b, (int)sizeof(b));
    if (n < 1) {
        return false;
    }
    int i = 1 + b[0]; /* the service centre */
    if (i + 1 > n) {
        return false;
    }
    uint8_t first = b[i++];
    if ((first & 0x03) != 0x00) {
        return false; /* not a SMS-DELIVER */
    }
    if (!get_address(b, n, &i, out->from, sizeof(out->from)) || i + 10 > n) {
        return false;
    }
    i++; /* PID */
    uint8_t dcs = b[i++];
    /* SCTS: YY MM DD hh mm ss TZ, each a swapped pair; TZ in quarters, bit 3 = minus */
    const uint8_t *t = b + i;
    int yy = bcd(t[0]);
    int64_t days = dt_days_from_civil(yy >= 90 ? 1900 + yy : 2000 + yy, bcd(t[1]), bcd(t[2]));
    int64_t secs = days * 86400 + bcd(t[3]) * 3600 + bcd(t[4]) * 60 + bcd(t[5]);
    int tz = (t[6] & 0x07) * 10 + (t[6] >> 4);
    out->time = secs - ((t[6] & 0x08) ? -tz : tz) * 900;
    i += 7;
    int udl = b[i++];
    out->voicemail = -1;
    if (dcs >= 0xC0 && dcs < 0xF0 && (dcs & 0x03) == 0) { /* TS 23.038: message waiting */
        out->voicemail = dcs & 0x08 ? 1 : 0;
        out->discard = dcs < 0xD0;
    }
    return get_user_data(first, dcs, udl, b + i, n - i, out);
}

bool sms_decode_submit(const char *hex, sms_deliver_t *out)
{
    uint8_t b[(SMS_PDU_HEX_MAX - 1) / 2];
    memset(out, 0, sizeof(*out));
    out->total = out->seq = 1;
    int n = unhex(hex, b, (int)sizeof(b));
    if (n < 1) {
        return false;
    }
    int i = 1 + b[0];
    if (i + 2 > n) {
        return false;
    }
    uint8_t first = b[i++];
    if ((first & 0x03) != 0x01) {
        return false; /* not a SMS-SUBMIT */
    }
    i++; /* message reference */
    if (!get_address(b, n, &i, out->from, sizeof(out->from)) || i + 3 > n) {
        return false;
    }
    i++; /* PID */
    uint8_t dcs = b[i++];
    int vpf = first >> 3 & 3; /* validity period: none, enhanced (7), relative (1), absolute (7) */
    i += vpf == 0 ? 0 : vpf == 2 ? 1 : 7;
    if (i + 1 > n) {
        return false;
    }
    int udl = b[i++];
    return get_user_data(first, dcs, udl, b + i, n - i, out);
}

/* ---- For the simulator's modem ---- */

int sms_encode_deliver(const char *from, int64_t time, const char *text, int part, uint8_t ref,
                       char *hex, int cap)
{
    buf_t o = {.n = 0};
    put(&o, 0x00); /* no service centre address */
    int first_at = o.n;
    put(&o, 0x04); /* SMS-DELIVER, no more messages to send */
    bool name = false;
    for (const char *p = from; *p; p++) {
        if ((*p < '0' || *p > '9') && *p != '+') {
            name = true;
        }
    }
    if (name) { /* an alphanumeric sender */
        uint8_t sept[11];
        int n = 0;
        for (const char *p = from; *p && n < 11;) {
            int32_t c = utf8_next(&p);
            uint8_t g;
            if (gsm7_of(c, &g) == 1) {
                sept[n++] = g;
            }
        }
        buf_t a = {.n = 0};
        pack7(&a, sept, n, 0);
        put(&o, (uint8_t)(a.n * 2));
        put(&o, 0xD0);
        for (int i = 0; i < a.n; i++) {
            put(&o, a.b[i]);
        }
    } else if (!put_address(&o, from)) {
        return 0;
    }
    put(&o, 0x00);
    sms_alphabet_t al;
    int left;
    if (!sms_parts(text, &al, &left)) {
        return 0;
    }
    put(&o, al == SMS_GSM7 ? 0x00 : 0x08);
    int32_t days = dt_day_of(time);
    int y, m, d;
    dt_civil_from_days(days, &y, &m, &d);
    int s = (int)(time - (int64_t)days * 86400);
    int v[6] = {y % 100, m, d, s / 3600, s / 60 % 60, s % 60};
    for (int i = 0; i < 6; i++) {
        put(&o, (uint8_t)((v[i] % 10) << 4 | v[i] / 10));
    }
    put(&o, 0x00); /* UTC */
    uint8_t first = 0x04;
    if (!put_user_data(&o, text, part, ref, &first)) {
        return 0;
    }
    o.b[first_at] = first;
    return to_hex(&o, hex, cap);
}
