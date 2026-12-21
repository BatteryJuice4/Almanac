#include "os/json.h"

#include <string.h>

#define MAX_DEPTH 16 /* json_skip nesting limit */

void json_init(json_t *j, const char *text, size_t len)
{
    j->p = text;
    j->end = text + len;
    j->err = false;
    j->depth = 0;
    j->first = 0;
}

static void ws(json_t *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) {
        j->p++;
    }
}

static bool lit(json_t *j, const char *s)
{
    size_t n = strlen(s);
    if ((size_t)(j->end - j->p) >= n && memcmp(j->p, s, n) == 0) {
        j->p += n;
        return true;
    }
    return false;
}

json_type_t json_peek(json_t *j)
{
    ws(j);
    if (j->err || j->p >= j->end) {
        return JSON_NONE;
    }
    switch (*j->p) {
    case '{':
        return JSON_OBJ;
    case '[':
        return JSON_ARR;
    case '"':
        return JSON_STR;
    case 't':
    case 'f':
        return JSON_BOOL;
    case 'n':
        return JSON_NULL;
    default:
        return (*j->p == '-' || (*j->p >= '0' && *j->p <= '9')) ? JSON_NUM : JSON_NONE;
    }
}

static bool expect(json_t *j, char c)
{
    ws(j);
    if (!j->err && j->p < j->end && *j->p == c) {
        j->p++;
        return true;
    }
    j->err = true;
    return false;
}


/* After an element: consumes ',' (true: more follow) or the closer (false). */
static bool more(json_t *j, char closer, bool first)
{
    ws(j);
    if (j->err || j->p >= j->end) {
        j->err = true;
        return false;
    }
    if (*j->p == closer) {
        j->p++;
        return false;
    }
    if (!first) {
        if (*j->p != ',') {
            j->err = true;
            return false;
        }
        j->p++;
        ws(j);
    }
    return true;
}

/* Each container depth keeps a "no element read yet" bit. */
static bool take_first(json_t *j)
{
    if (j->depth == 0 || j->depth > 32) {
        return false;
    }
    uint32_t bit = 1u << (j->depth - 1);
    bool first = (j->first & bit) != 0;
    j->first &= ~bit;
    return first;
}

static bool open_container(json_t *j, char c)
{
    if (!expect(j, c)) {
        return false;
    }
    j->depth++;
    if (j->depth <= 32) {
        j->first |= 1u << (j->depth - 1);
    }
    return true;
}

static bool next_in(json_t *j, char closer)
{
    bool m = more(j, closer, take_first(j));
    if (!m && j->depth > 0) {
        j->depth--;
    }
    return m;
}

static bool read_str(json_t *j, char *out, size_t cap);

bool json_obj_key(json_t *j, char *key, size_t cap)
{
    if (!next_in(j, '}')) {
        return false;
    }
    if (!read_str(j, key, cap) || !expect(j, ':')) {
        j->err = true;
        return false;
    }
    return true;
}

bool json_obj_begin(json_t *j)
{
    return open_container(j, '{');
}

bool json_arr_begin(json_t *j)
{
    return open_container(j, '[');
}

bool json_arr_next(json_t *j)
{
    return next_in(j, ']');
}

static void put_utf8(char *out, size_t cap, size_t *n, uint32_t cp)
{
    char tmp[4];
    int k;
    if (cp < 0x80) {
        tmp[0] = (char)cp;
        k = 1;
    } else if (cp < 0x800) {
        tmp[0] = (char)(0xC0 | (cp >> 6));
        tmp[1] = (char)(0x80 | (cp & 0x3F));
        k = 2;
    } else {
        tmp[0] = (char)(0xE0 | (cp >> 12));
        tmp[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        tmp[2] = (char)(0x80 | (cp & 0x3F));
        k = 3;
    }
    if (out && *n + (size_t)k < cap) {
        memcpy(out + *n, tmp, (size_t)k);
        *n += (size_t)k;
    }
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* Reads a string at p (out may be NULL to skip). */
/* On any failure out is left empty (callers use it as a string either way: fuzzing found a
 * broken string leaving it unterminated). */
static bool read_str(json_t *j, char *out, size_t cap)
{
    if (out && cap) {
        out[0] = '\0';
    }
    ws(j);
    if (j->p >= j->end || *j->p != '"') {
        j->err = true;
        return false;
    }
    j->p++;
    size_t n = 0;
    while (j->p < j->end && *j->p != '"') {
        const char *run = j->p; /* plain text up to the next escape, at once */
        const char *p = run, *end = j->end;
        while (p < end && *p != '"' && *p != '\\' && (unsigned char)*p >= 0x20) {
            p++;
        }
        j->p = p;
        if (p > run) {
            size_t len = (size_t)(p - run);
            if (out && n + 1 < cap) {
                len = len < cap - 1 - n ? len : cap - 1 - n;
                memcpy(out + n, run, len);
                n += len;
            }
            continue;
        }
        if (*j->p++ != '\\') { /* a control character */
            goto fail;
        }
        if (j->p >= j->end) {
            break;
        }
        char e = *j->p++;
        uint32_t cp;
        switch (e) {
        case 'n':
            cp = '\n';
            break;
        case 't':
            cp = '\t';
            break;
        case 'r':
            cp = '\r';
            break;
        case 'b':
            cp = '\b';
            break;
        case 'f':
            cp = '\f';
            break;
        case '"':
        case '\\':
        case '/':
            cp = (uint32_t)e;
            break;
        case 'u': {
            cp = 0;
            for (int i = 0; i < 4; i++) {
                int h = j->p < j->end ? hexval(*j->p++) : -1;
                if (h < 0) {
                    goto fail;
                }
                cp = cp << 4 | (uint32_t)h;
            }
            break;
        }
        default:
            goto fail;
        }
        put_utf8(out, cap, &n, cp);
    }
    if (j->p >= j->end) {
        goto fail;
    }
    j->p++; /* closing quote */
    if (out && cap) {
        out[n] = '\0';
    }
    return true;
fail:
    j->err = true;
    if (out && cap) {
        out[0] = '\0';
    }
    return false;
}

bool json_get_str(json_t *j, char *out, size_t cap)
{
    if (out && cap) {
        out[0] = '\0';
    }
    if (json_peek(j) != JSON_STR) {
        json_skip(j);
        j->err = true;
        return false;
    }
    return read_str(j, out, cap);
}

bool json_get_dec(json_t *j, int decimals, int32_t *out)
{
    if (json_peek(j) != JSON_NUM || decimals < 0 || decimals > 6) {
        json_skip(j);
        j->err = true;
        return false;
    }
    bool neg = *j->p == '-';
    if (neg) {
        j->p++;
    }
    /* All digits as one integer, and where the point was. */
    int64_t v = 0;
    int digits = 0, frac = 0, dropped = 0;
    bool point = false, round_up = false;
    while (j->p < j->end && ((*j->p >= '0' && *j->p <= '9') || (*j->p == '.' && !point))) {
        char c = *j->p++;
        if (c == '.') {
            point = true;
            continue;
        }
        digits++;
        if (v > (int64_t)1 << 50) { /* more digits than matter: only the first rounds */
            if (dropped++ == 0) {
                round_up = c >= '5';
            }
            if (!point) {
                frac--; /* a dropped whole digit still counts */
            }
            continue;
        }
        v = v * 10 + (c - '0');
        if (point) {
            frac++;
        }
    }
    int exp = 0;
    if (j->p < j->end && (*j->p == 'e' || *j->p == 'E')) {
        j->p++;
        bool eneg = j->p < j->end && *j->p == '-';
        if (j->p < j->end && (*j->p == '-' || *j->p == '+')) {
            j->p++;
        }
        int ed = 0;
        while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
            exp = exp * 10 + (*j->p++ - '0');
            if (exp > 30) {
                j->err = true;
            }
            ed++;
        }
        if (!ed) {
            j->err = true;
        }
        exp = eneg ? -exp : exp;
    }
    if (!digits || j->err) {
        j->err = true;
        return false;
    }
    /* value = v * 10^(exp - frac); wanted: value * 10^decimals */
    int shift = exp - frac + decimals;
    if (round_up && dropped && shift >= 0) {
        v++;
    }
    for (; shift > 0; shift--) {
        v *= 10;
        if (v > INT32_MAX) {
            j->err = true;
            return false;
        }
    }
    if (shift < 0) {
        int64_t div = 1;
        for (; shift < 0 && div <= (int64_t)1 << 56; shift++) {
            div *= 10;
        }
        v = shift < 0 ? 0 : (v + div / 2) / div;
    }
    if (v > INT32_MAX) {
        j->err = true;
        return false;
    }
    *out = (int32_t)(neg ? -v : v);
    return true;
}

bool json_get_int(json_t *j, int32_t *out)
{
    if (json_peek(j) != JSON_NUM) {
        json_skip(j);
        j->err = true;
        return false;
    }
    bool neg = *j->p == '-';
    if (neg) {
        j->p++;
    }
    int64_t v = 0;
    int digits = 0;
    while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
        v = v * 10 + (*j->p++ - '0');
        if (v > INT32_MAX) {
            j->err = true;
        }
        digits++;
    }
    if (!digits || (j->p < j->end && (*j->p == '.' || *j->p == 'e' || *j->p == 'E'))) {
        j->err = true;
        json_skip(j);
        return false;
    }
    if (j->err) {
        return false;
    }
    *out = (int32_t)(neg ? -v : v);
    return true;
}

bool json_get_u32(json_t *j, uint32_t *out)
{
    if (json_peek(j) != JSON_NUM || *j->p == '-') {
        json_skip(j);
        j->err = true;
        return false;
    }
    uint64_t v = 0;
    int digits = 0;
    while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
        v = v * 10 + (uint64_t)(*j->p++ - '0');
        if (v > UINT32_MAX) {
            j->err = true;
        }
        digits++;
    }
    if (!digits || (j->p < j->end && (*j->p == '.' || *j->p == 'e' || *j->p == 'E'))) {
        j->err = true;
        json_skip(j);
        return false;
    }
    if (j->err) {
        return false;
    }
    *out = (uint32_t)v;
    return true;
}

bool json_get_bool(json_t *j, bool *out)
{
    ws(j);
    if (lit(j, "true")) {
        *out = true;
        return true;
    }
    if (lit(j, "false")) {
        *out = false;
        return true;
    }
    json_skip(j);
    j->err = true;
    return false;
}

static void skip_depth(json_t *j, int depth)
{
    if (depth > MAX_DEPTH) {
        j->err = true;
        return;
    }
    switch (json_peek(j)) {
    case JSON_OBJ:
        json_obj_begin(j);
        while (!j->err && json_obj_key(j, NULL, 0)) {
            skip_depth(j, depth + 1);
        }
        break;
    case JSON_ARR:
        json_arr_begin(j);
        while (!j->err && json_arr_next(j)) {
            skip_depth(j, depth + 1);
        }
        break;
    case JSON_STR:
        read_str(j, NULL, 0);
        break;
    case JSON_NUM:
        if (*j->p == '-') {
            j->p++;
        }
        while (j->p < j->end && ((*j->p >= '0' && *j->p <= '9') || *j->p == '.' || *j->p == 'e' ||
                                 *j->p == 'E' || *j->p == '+' || *j->p == '-')) {
            j->p++;
        }
        break;
    case JSON_BOOL:
        if (!lit(j, "true") && !lit(j, "false")) {
            j->err = true;
        }
        break;
    case JSON_NULL:
        if (!lit(j, "null")) {
            j->err = true;
        }
        break;
    default:
        j->err = true;
        break;
    }
}

void json_skip(json_t *j)
{
    skip_depth(j, 0);
}

bool json_at_end(json_t *j)
{
    ws(j);
    return j->p >= j->end;
}

void json_write_str(fs_writer_t *w, const char *s)
{
    fs_writer_put(w, "\"", 1);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            char e[2] = {'\\', (char)c};
            fs_writer_put(w, e, 2);
        } else if (c == '\n') {
            fs_writer_put(w, "\\n", 2);
        } else if (c == '\t') {
            fs_writer_put(w, "\\t", 2);
        } else if (c < 0x20) {
            fs_writer_printf(w, "\\u%04x", c);
        } else {
            fs_writer_put(w, (const char *)&c, 1);
        }
    }
    fs_writer_put(w, "\"", 1);
}
