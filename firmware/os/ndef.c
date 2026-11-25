#include "os/ndef.h"

#include <stdio.h>
#include <string.h>

#define F_MB 0x80
#define F_ME 0x40
#define F_CF 0x20
#define F_SR 0x10
#define F_IL 0x08

/* ---- Reading --------------------------------------------------------------------------- */

void ndef_iter_init(ndef_iter_t *it, const uint8_t *msg, uint32_t len)
{
    memset(it, 0, sizeof(*it));
    it->msg = msg;
    it->len = len;
    it->done = len == 0;
}

bool ndef_next(ndef_iter_t *it, ndef_rec_t *out)
{
    if (it->done || it->err) {
        return false;
    }
    const uint8_t *m = it->msg;
    uint32_t p = it->pos, n = it->len;
    if (n - p < 3) {
        it->err = true;
        return false;
    }
    uint8_t h = m[p++];
    memset(out, 0, sizeof(*out));
    out->tnf = h & 7;
    out->chunked = (h & F_CF) != 0;
    out->type_len = m[p++];
    if (h & F_SR) {
        out->len = m[p++];
    } else {
        if (n - p < 4) {
            it->err = true;
            return false;
        }
        out->len = (uint32_t)m[p] << 24 | (uint32_t)m[p + 1] << 16 | (uint32_t)m[p + 2] << 8 | m[p + 3];
        p += 4;
    }
    if (h & F_IL) {
        if (p >= n) {
            it->err = true;
            return false;
        }
        out->id_len = m[p++];
    }
    uint64_t need = (uint64_t)out->type_len + out->id_len + out->len;
    if (need > n - p) {
        it->err = true;
        return false;
    }
    out->type = m + p;
    p += out->type_len;
    out->id = m + p;
    p += out->id_len;
    out->payload = m + p;
    p += out->len;
    it->pos = p;
    if ((h & F_ME) || p >= n) {
        it->done = true;
    }
    return true;
}

bool ndef_valid(const uint8_t *msg, uint32_t len, int *n)
{
    ndef_iter_t it;
    ndef_rec_t r;
    int k = 0;
    ndef_iter_init(&it, msg, len);
    while (ndef_next(&it, &r)) {
        k++;
    }
    if (n) {
        *n = k;
    }
    return !it.err && k > 0;
}

bool ndef_is(const ndef_rec_t *r, uint8_t tnf, const char *type)
{
    size_t n = strlen(type);
    return r->tnf == tnf && r->type_len == n && !memcmp(r->type, type, n);
}

/* NFC Forum URI record prefix codes. */
static const char *const s_prefix[] = {
    "",           "http://www.", "https://www.", "http://",     "https://",
    "tel:",       "mailto:",     "ftp://anonymous:anonymous@", "ftp://ftp.",
    "ftps://",    "sftp://",     "smb://",      "nfs://",      "ftp://",
    "dav://",     "news:",       "telnet://",   "imap:",       "rtsp://",
    "urn:",       "pop:",        "sip:",        "sips:",       "tftp:",
    "btspp://",   "btl2cap://",  "btgoep://",   "tcpobex://",  "irdaobex://",
    "file://",    "urn:epc:id:", "urn:epc:tag:", "urn:epc:pat:", "urn:epc:raw:",
    "urn:epc:",   "urn:nfc:",
};
#define N_PREFIX ((int)(sizeof(s_prefix) / sizeof(s_prefix[0])))

/* Copies len bytes as text (control characters shown as spaces). */
static void put_text(char *out, int cap, const uint8_t *s, uint32_t len)
{
    int o = (int)strlen(out);
    for (uint32_t i = 0; i < len && o < cap - 1; i++) {
        out[o++] = s[i] < 0x20 ? ' ' : (char)s[i];
    }
    out[o] = '\0';
}

bool ndef_uri(const ndef_rec_t *r, char *out, int cap)
{
    out[0] = '\0';
    if (ndef_is(r, NDEF_TNF_WELL_KNOWN, "U") && r->len >= 1) {
        uint8_t code = r->payload[0];
        snprintf(out, (size_t)cap, "%s", code < N_PREFIX ? s_prefix[code] : "");
        put_text(out, cap, r->payload + 1, r->len - 1);
        return true;
    }
    if (r->tnf == NDEF_TNF_URI) {
        put_text(out, cap, r->type, r->type_len);
        return true;
    }
    return false;
}

bool ndef_text(const ndef_rec_t *r, char *out, int cap)
{
    out[0] = '\0';
    if (!ndef_is(r, NDEF_TNF_WELL_KNOWN, "T") || r->len < 1) {
        return false;
    }
    uint8_t st = r->payload[0];
    uint32_t lang = st & 0x3f;
    if (lang + 1 > r->len) {
        return false;
    }
    if (st & 0x80) { /* UTF-16: keep the ASCII characters */
        const uint8_t *p = r->payload + 1 + lang;
        uint32_t n = r->len - 1 - lang;
        bool be = !(n >= 2 && p[0] == 0xff && p[1] == 0xfe); /* BOM, else big-endian */
        int o = 0;
        for (uint32_t i = (n >= 2 && (p[0] == 0xff || p[0] == 0xfe)) ? 2 : 0; i + 1 < n && o < cap - 1;
             i += 2) {
            unsigned c = be ? (unsigned)p[i] << 8 | p[i + 1] : (unsigned)p[i + 1] << 8 | p[i];
            out[o++] = c >= 0x20 && c < 0x7f ? (char)c : '?';
        }
        out[o] = '\0';
        return true;
    }
    put_text(out, cap, r->payload + 1 + lang, r->len - 1 - lang);
    return true;
}

/* Wi-Fi Simple Configuration credential: the network name (attribute 0x1045). */
static bool wifi_ssid(const uint8_t *p, uint32_t n, char *out, int cap)
{
    for (uint32_t i = 0; i + 4 <= n;) {
        unsigned t = (unsigned)p[i] << 8 | p[i + 1], len = (unsigned)p[i + 2] << 8 | p[i + 3];
        if (i + 4 + len > n) {
            return false;
        }
        if (t == 0x1045) {
            out[0] = '\0';
            put_text(out, cap, p + i + 4, len);
            return true;
        }
        if (t == 0x100e && wifi_ssid(p + i + 4, len, out, cap)) { /* inside the credential */
            return true;
        }
        i += 4 + len;
    }
    return false;
}

/* A vCard's FN (or N) line. */
static bool vcard_name(const uint8_t *p, uint32_t n, char *out, int cap)
{
    for (uint32_t i = 0; i < n;) {
        uint32_t e = i;
        while (e < n && p[e] != '\n' && p[e] != '\r') {
            e++;
        }
        if (e - i > 3 && !memcmp(p + i, "FN:", 3)) {
            out[0] = '\0';
            put_text(out, cap, p + i + 3, e - i - 3);
            return true;
        }
        i = e + 1;
    }
    return false;
}

static void size_text(uint32_t n, char *out, int cap)
{
    if (n < 1024) {
        snprintf(out, (size_t)cap, "%lu bytes", (unsigned long)n);
    } else {
        snprintf(out, (size_t)cap, "%lu KB", (unsigned long)((n + 512) / 1024));
    }
}

void ndef_describe(const ndef_rec_t *r, char *out, int cap)
{
    char s[96];
    out[0] = '\0';
    if (ndef_uri(r, s, sizeof(s))) {
        snprintf(out, (size_t)cap, "Link: %s", s);
    } else if (ndef_text(r, s, sizeof(s))) {
        snprintf(out, (size_t)cap, "Text: %s", s);
    } else if (ndef_is(r, NDEF_TNF_WELL_KNOWN, "Sp")) {
        ndef_iter_t it;
        ndef_rec_t in;
        ndef_iter_init(&it, r->payload, r->len);
        snprintf(out, (size_t)cap, "Smart poster");
        while (ndef_next(&it, &in)) {
            if (ndef_uri(&in, s, sizeof(s))) {
                snprintf(out, (size_t)cap, "Smart poster: %s", s);
                break;
            }
        }
    } else if (ndef_is(r, NDEF_TNF_WELL_KNOWN, "Hs") || ndef_is(r, NDEF_TNF_WELL_KNOWN, "Hr")) {
        snprintf(out, (size_t)cap, "Connection handover");
    } else if (ndef_is(r, NDEF_TNF_MIME, "application/vnd.wfa.wsc")) {
        if (wifi_ssid(r->payload, r->len, s, sizeof(s))) {
            snprintf(out, (size_t)cap, "Wi-Fi: %s", s);
        } else {
            snprintf(out, (size_t)cap, "Wi-Fi network");
        }
    } else if (ndef_is(r, NDEF_TNF_MIME, "text/vcard") || ndef_is(r, NDEF_TNF_MIME, "text/x-vcard")) {
        if (vcard_name(r->payload, r->len, s, sizeof(s))) {
            snprintf(out, (size_t)cap, "Contact: %s", s);
        } else {
            snprintf(out, (size_t)cap, "Contact");
        }
    } else if (ndef_is(r, NDEF_TNF_MIME, "application/vnd.bluetooth.le.oob") ||
               ndef_is(r, NDEF_TNF_MIME, "application/vnd.bluetooth.ep.oob")) {
        snprintf(out, (size_t)cap, "Bluetooth pairing");
    } else if (ndef_is(r, NDEF_TNF_EXTERNAL, "android.com:pkg")) {
        s[0] = '\0';
        put_text(s, sizeof(s), r->payload, r->len);
        snprintf(out, (size_t)cap, "Android app: %s", s);
    } else if (r->tnf == NDEF_TNF_MIME || r->tnf == NDEF_TNF_EXTERNAL) {
        char t[48] = "", z[16];
        put_text(t, sizeof(t), r->type, r->type_len);
        size_text(r->len, z, sizeof(z));
        snprintf(out, (size_t)cap, "%s %s (%s)", r->tnf == NDEF_TNF_MIME ? "Data" : "App data", t, z);
    } else if (r->tnf == NDEF_TNF_EMPTY) {
        snprintf(out, (size_t)cap, "Empty record");
    } else {
        char z[16];
        size_text(r->len, z, sizeof(z));
        snprintf(out, (size_t)cap, "Record (%s)", z);
    }
}

/* ---- Writing --------------------------------------------------------------------------- */

void ndef_w_init(ndef_writer_t *w, uint8_t *buf, uint32_t cap)
{
    w->buf = buf;
    w->cap = cap;
    w->len = 0;
    w->last = UINT32_MAX;
    w->err = false;
}

static void put(ndef_writer_t *w, const void *data, uint32_t n)
{
    if (w->err || n > w->cap - w->len) {
        w->err = true;
        return;
    }
    if (n) {
        memcpy(w->buf + w->len, data, n);
    }
    w->len += n;
}

static void put_u8(ndef_writer_t *w, uint8_t v)
{
    put(w, &v, 1);
}

void ndef_w_add(ndef_writer_t *w, uint8_t tnf, const char *type, const uint8_t *id, uint8_t id_len,
                const uint8_t *payload, uint32_t len)
{
    size_t tl = type ? strlen(type) : 0;
    if (tl > 255) {
        w->err = true;
        return;
    }
    uint32_t at = w->len;
    uint8_t h = (uint8_t)(tnf & 7);
    h |= w->last == UINT32_MAX ? F_MB : 0;
    h |= len < 256 ? F_SR : 0;
    h |= id_len ? F_IL : 0;
    put_u8(w, h);
    put_u8(w, (uint8_t)tl);
    if (len < 256) {
        put_u8(w, (uint8_t)len);
    } else {
        uint8_t b[4] = {(uint8_t)(len >> 24), (uint8_t)(len >> 16), (uint8_t)(len >> 8), (uint8_t)len};
        put(w, b, 4);
    }
    if (id_len) {
        put_u8(w, id_len);
    }
    put(w, type, (uint32_t)tl);
    put(w, id, id_len);
    put(w, payload, len);
    if (!w->err) {
        w->last = at;
    }
}

void ndef_w_uri(ndef_writer_t *w, const char *uri)
{
    /* The longest prefix that matches (the codes above 0 are tried; 0 is "none"). */
    int best = 0;
    size_t best_len = 0;
    for (int i = 1; i < N_PREFIX; i++) {
        size_t n = strlen(s_prefix[i]);
        if (n > best_len && !strncmp(uri, s_prefix[i], n)) {
            best = i;
            best_len = n;
        }
    }
    uint8_t buf[256];
    size_t rest = strlen(uri) - best_len;
    if (rest + 1 > sizeof(buf)) {
        w->err = true;
        return;
    }
    buf[0] = (uint8_t)best;
    memcpy(buf + 1, uri + best_len, rest);
    ndef_w_add(w, NDEF_TNF_WELL_KNOWN, "U", NULL, 0, buf, (uint32_t)(rest + 1));
}

void ndef_w_text(ndef_writer_t *w, const char *lang, const char *text)
{
    size_t ll = strlen(lang), tl = strlen(text);
    uint8_t buf[512];
    if (ll > 63 || 1 + ll + tl > sizeof(buf)) {
        w->err = true;
        return;
    }
    buf[0] = (uint8_t)ll; /* UTF-8 */
    memcpy(buf + 1, lang, ll);
    memcpy(buf + 1 + ll, text, tl);
    ndef_w_add(w, NDEF_TNF_WELL_KNOWN, "T", NULL, 0, buf, (uint32_t)(1 + ll + tl));
}

void ndef_w_mime(ndef_writer_t *w, const char *mime, const uint8_t *data, uint32_t len)
{
    ndef_w_add(w, NDEF_TNF_MIME, mime, NULL, 0, data, len);
}

int ndef_w_finish(ndef_writer_t *w)
{
    if (w->err || w->last == UINT32_MAX) {
        return -1;
    }
    w->buf[w->last] |= F_ME;
    return (int)w->len;
}

/* ---- Type 2 TLVs ----------------------------------------------------------------------- */

bool ndef_t2_find(const uint8_t *mem, uint32_t size, uint32_t *off, uint32_t *len)
{
    for (uint32_t p = 16; p < size;) {
        uint8_t t = mem[p++];
        if (t == 0x00) {
            continue; /* NULL TLV */
        }
        if (t == 0xfe || p >= size) {
            return false; /* terminator */
        }
        uint32_t n = mem[p++];
        if (n == 0xff) {
            if (p + 2 > size) {
                return false;
            }
            n = (uint32_t)mem[p] << 8 | mem[p + 1];
            p += 2;
        }
        if (n > size - p) {
            return false;
        }
        if (t == 0x03) {
            *off = p;
            *len = n;
            return true;
        }
        p += n;
    }
    return false;
}

int ndef_t2_wrap(const uint8_t *msg, uint32_t len, uint8_t *out, uint32_t cap)
{
    uint32_t hdr = len < 0xff ? 2 : 4;
    if (len > 0xfffe || hdr + len + 1 > cap) {
        return -1;
    }
    uint32_t o = 0;
    out[o++] = 0x03;
    if (len < 0xff) {
        out[o++] = (uint8_t)len;
    } else {
        out[o++] = 0xff;
        out[o++] = (uint8_t)(len >> 8);
        out[o++] = (uint8_t)len;
    }
    memcpy(out + o, msg, len);
    o += len;
    out[o++] = 0xfe;
    return (int)o;
}
