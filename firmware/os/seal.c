/*
 * seal.c — encrypted private records (seal.h, docs/private.md).
 */
#include "os/seal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/crypto.h"
#include "os/fs.h"

#define TAG "seal"

#define WRAP_LEN  (12 + 32 + 16) /* IV, key, tag */
#define SALT_LEN  16
#define FILE_CAP  1024
#define CODE_ABC  "ABCDEFGHJKLMNPQRSTUVWXYZ" /* 24 letters: no I or O */
#define HEADER    "almanac-private-key 1"

static uint8_t s_key[32];
static bool s_ready;
static bool s_held; /* seal_hold: the key put aside */
static bool s_turning_off; /* seal_begin_off: enabled() says no, the key still opens */
static bool s_known;        /* seal_enabled's answer, read at s_known_at (0: not yet) */
static uint64_t s_known_at;
static unsigned s_gen = 1;

/* ---- base64 ---------------------------------------------------------------------------- */

static const char k_b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int seal_b64_encode(const uint8_t *in, size_t len, char *out, size_t cap)
{
    size_t need = (len + 2) / 3 * 4 + 1;
    if (need > cap) {
        return -1;
    }
    size_t o = 0;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < len) {
            v |= (uint32_t)in[i + 1] << 8;
        }
        if (i + 2 < len) {
            v |= in[i + 2];
        }
        out[o++] = k_b64[(v >> 18) & 63];
        out[o++] = k_b64[(v >> 12) & 63];
        out[o++] = i + 1 < len ? k_b64[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < len ? k_b64[v & 63] : '=';
    }
    out[o] = '\0';
    return (int)o;
}

static int b64_val(char c)
{
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9') {
        return c - '0' + 52;
    }
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}

int seal_b64_decode(const char *in, size_t len, uint8_t *out, size_t cap)
{
    uint32_t v = 0;
    int bits = 0;
    size_t o = 0;
    for (size_t i = 0; i < len; i++) {
        char c = in[i];
        if (c == '=') {
            break;
        }
        int d = b64_val(c);
        if (d < 0) {
            return -1;
        }
        v = (v << 6) | (uint32_t)d;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (o >= cap) {
                return -1;
            }
            out[o++] = (uint8_t)(v >> bits);
        }
    }
    return (int)o;
}

/* ---- Values ---------------------------------------------------------------------------- */

bool seal_ready(void)
{
    return s_ready && !s_held;
}

void seal_hold(bool on)
{
    if (on != s_held) {
        s_held = on;
        s_known_at = 0; /* (a sync works on two folders in turn: read the key file again) */
        if (s_ready) {
            s_gen++;
        }
    }
}

unsigned seal_generation(void)
{
    return s_gen;
}

bool seal_is_sealed(const char *value)
{
    return value && !strncmp(value, SEAL_MARK, SEAL_MARK_LEN);
}

bool seal_text(const char *name, const char *in, size_t len, char *out, size_t cap)
{
    if (!seal_ready() || cap < SEAL_GROW(len)) {
        return false;
    }
    /* IV, text and tag at the end of out, then base64 written from its start: each group
     * of 3 bytes is read before its 4 letters are written, and the letters never reach
     * bytes not yet read (cap >= SEAL_GROW). */
    size_t raw = 12 + len + 16;
    uint8_t *buf = (uint8_t *)out + cap - raw;
    memmove(buf + 12, in, len);
    crypto_random(buf, 12);
    crypto_gcm_seal(s_key, buf, name, strlen(name), buf + 12, len, buf + 12, buf + 12 + len);
    memcpy(out, SEAL_MARK, SEAL_MARK_LEN);
    return seal_b64_encode(buf, raw, out + SEAL_MARK_LEN, cap - SEAL_MARK_LEN) >= 0;
}

/* Decoded bytes (IV, text, tag) in buf[0..n) opened in place; the text is moved to buf[0]
 * and NUL-terminated (buf has n + 1 bytes or more). Returns its length or -1. */
static int open_raw(const char *name, uint8_t *buf, int n)
{
    if (n < 28) {
        return -1;
    }
    size_t len = (size_t)n - 28;
    uint8_t iv[12], tag[16];
    memcpy(iv, buf, 12);
    memcpy(tag, buf + 12 + len, 16);
    if (!crypto_gcm_open(s_key, iv, name, strlen(name), buf + 12, len, buf, tag)) {
        return -1;
    }
    buf[len] = 0;
    return (int)len;
}

int seal_open(const char *name, const char *sealed, char *out, size_t cap)
{
    if (cap > 0) {
        out[0] = '\0';
    }
    if (!seal_ready() || !seal_is_sealed(sealed) || cap == 0) {
        return -1;
    }
    const char *b = sealed + SEAL_MARK_LEN;
    size_t blen = strcspn(b, "\r\n");
    int n = seal_b64_decode(b, blen, (uint8_t *)out, cap - 1);
    int len = n < 0 ? -1 : open_raw(name, (uint8_t *)out, n);
    if (len < 0) {
        crypto_wipe(out, cap);
        out[0] = '\0';
    }
    return len;
}

int seal_open_in_place(const char *name, char *value)
{
    if (!seal_is_sealed(value)) {
        return 0;
    }
    int len = -1;
    if (seal_ready()) { /* base64 decodes behind where it reads: in place */
        size_t blen = strlen(value + SEAL_MARK_LEN);
        memmove(value, value + SEAL_MARK_LEN, blen + 1);
        int n = seal_b64_decode(value, blen, (uint8_t *)value, blen);
        len = n < 0 ? -1 : open_raw(name, (uint8_t *)value, n);
    }
    if (len < 0) {
        value[0] = '\0';
        return -1;
    }
    return 1;
}

/* ---- The key file ---------------------------------------------------------------------- */

static void hex(const uint8_t *in, size_t len, char *out)
{
    for (size_t i = 0; i < len; i++) {
        snprintf(out + 2 * i, 3, "%02x", in[i]);
    }
}

static bool unhex(const char *in, size_t len, uint8_t *out)
{
    for (size_t i = 0; i < len; i++) {
        unsigned v;
        if (sscanf(in + 2 * i, "%2x", &v) != 1) {
            return false;
        }
        out[i] = (uint8_t)v;
    }
    return true;
}

/* The key's check value: shows a key opened from a file is the one the records use. */
static void check_of(const uint8_t key[32], char out[17])
{
    uint8_t d[32];
    crypto_hmac_sha256(key, 32, "almanac key check", 17, d);
    hex(d, 8, out);
}

static int read_keys(char *buf, int cap)
{
    int n = fs_read_file(SEAL_KEY_FILE, buf, cap - 1);
    if (n <= 0) {
        n = fs_read_file(SEAL_KEY_COPY, buf, cap - 1);
    }
    if (n <= 0 || strncmp(buf, HEADER, strlen(HEADER)) != 0) {
        return -1;
    }
    buf[n] = '\0';
    return n;
}

bool seal_enabled(void)
{
    if (s_turning_off) {
        return false;
    }
    /* Asked for each record written: the file is read again at most once a second (or
     * when this module changes it). */
    uint64_t now = hal_time_ms();
    if (s_known_at && now - s_known_at < 1000) {
        return s_known;
    }
    char buf[FILE_CAP];
    s_known = read_keys(buf, sizeof(buf)) > 0;
    s_known_at = now ? now : 1;
    return s_known;
}

/* The wrapped key on the line starting with `kind` in the file text. */
static bool find_line(const char *text, const char *kind, uint32_t *rounds, uint8_t salt[SALT_LEN],
                      uint8_t wrap[WRAP_LEN])
{
    size_t kl = strlen(kind);
    for (const char *p = text; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL) {
        if (strncmp(p, kind, kl) || p[kl] != ' ') {
            continue;
        }
        char s[2 * SALT_LEN + 1], w[2 * WRAP_LEN + 1];
        unsigned long r;
        if (sscanf(p + kl + 1, "%lu %32s %120s", &r, s, w) != 3 || strlen(s) != 2 * SALT_LEN ||
            strlen(w) != 2 * WRAP_LEN) {
            return false;
        }
        *rounds = (uint32_t)r;
        return unhex(s, SALT_LEN, salt) && unhex(w, WRAP_LEN, wrap);
    }
    return false;
}

static bool check_ok(const char *text, const uint8_t key[32])
{
    const char *c = strstr(text, "\ncheck ");
    char want[17];
    check_of(key, want);
    return c && !strncmp(c + 7, want, 16);
}

static void have_key(const uint8_t key[32])
{
    memcpy(s_key, key, 32);
    if (!s_ready) {
        s_ready = true;
        s_gen++;
    }
}

/* Opens the key wrapped on line `kind` with the key derived from secret. */
static bool unwrap(const char *kind, const void *secret, size_t slen, bool derive)
{
    char text[FILE_CAP];
    uint32_t rounds;
    uint8_t salt[SALT_LEN], wrap[WRAP_LEN], kek[32], key[32];
    if (read_keys(text, sizeof(text)) < 0 || !find_line(text, kind, &rounds, salt, wrap)) {
        return false;
    }
    if (derive) {
        crypto_pbkdf2(secret, slen, salt, SALT_LEN, rounds, kek, sizeof(kek));
    } else {
        memcpy(kek, secret, 32);
    }
    bool ok = crypto_gcm_open(kek, wrap, kind, strlen(kind), wrap + 12, 32, key, wrap + 44) &&
              check_ok(text, key);
    if (ok) {
        have_key(key);
    }
    crypto_wipe(kek, sizeof(kek));
    crypto_wipe(key, sizeof(key));
    return ok;
}

bool seal_unlock_password(const char *pw)
{
    bool ok = unwrap("password", pw, strlen(pw), true);
    LOG_I(TAG, "%s", ok ? "opened with the password" : "the password did not open the key");
    return ok;
}

/* The code's letters only, upper case: SEAL_CODE_LEN of them, or false. */
static bool clean_code(const char *in, char out[SEAL_CODE_LEN + 1])
{
    int n = 0;
    for (; *in; in++) {
        char c = *in;
        if (c >= 'a' && c <= 'z') {
            c = (char)(c - 'a' + 'A');
        }
        if (c == ' ' || c == '-') {
            continue;
        }
        if (!strchr(CODE_ABC, c) || c == '\0' || n == SEAL_CODE_LEN) {
            return false;
        }
        out[n++] = c;
    }
    out[n] = '\0';
    return n == SEAL_CODE_LEN;
}

bool seal_unlock_code(const char *code)
{
    char c[SEAL_CODE_LEN + 1];
    bool ok = clean_code(code, c) && unwrap("recovery", c, SEAL_CODE_LEN, true);
    crypto_wipe(c, sizeof(c));
    LOG_I(TAG, "%s", ok ? "opened with the recovery code" : "the recovery code did not open the key");
    return ok;
}

bool seal_unlock_finger(const uint8_t fkey[32])
{
    char text[200];
    int n = fs_read_file(SEAL_FINGER_FILE, text, sizeof(text) - 1);
    if (n <= 0) {
        return false;
    }
    text[n] = '\0';
    uint8_t wrap[WRAP_LEN], key[32];
    char keys[FILE_CAP];
    const char *w = strstr(text, "finger ");
    bool ok = w && strlen(w + 7) >= 2 * WRAP_LEN && unhex(w + 7, WRAP_LEN, wrap) &&
              crypto_gcm_open(fkey, wrap, "finger", 6, wrap + 12, 32, key, wrap + 44) &&
              read_keys(keys, sizeof(keys)) > 0 && check_ok(keys, key);
    if (ok) {
        have_key(key);
    }
    crypto_wipe(key, sizeof(key));
    LOG_I(TAG, "%s", ok ? "opened with a finger" : "the finger's copy did not open the key");
    return ok;
}

void seal_forget(void)
{
    if (s_ready) {
        crypto_wipe(s_key, sizeof(s_key));
        s_ready = false;
        s_gen++;
        LOG_I(TAG, "key forgotten");
    }
}

/* A line "kind rounds salt wrapped" for the key in memory. */
static void wrap_line(const char *kind, const void *secret, size_t slen, uint32_t rounds, char *out,
                      size_t cap)
{
    uint8_t salt[SALT_LEN], wrap[WRAP_LEN], kek[32];
    char s[2 * SALT_LEN + 1], w[2 * WRAP_LEN + 1];
    crypto_random(salt, sizeof(salt));
    crypto_random(wrap, 12);
    crypto_pbkdf2(secret, slen, salt, SALT_LEN, rounds, kek, sizeof(kek));
    crypto_gcm_seal(kek, wrap, kind, strlen(kind), s_key, 32, wrap + 12, wrap + 44);
    hex(salt, SALT_LEN, s);
    hex(wrap, WRAP_LEN, w);
    snprintf(out, cap, "%s %lu %s %s\n", kind, (unsigned long)rounds, s, w);
    crypto_wipe(kek, sizeof(kek));
}

/* Writes the file from its lines (either may be NULL: kept from the file as it is). */
static bool write_keys(const char *pw_line, const char *code_line)
{
    char old[FILE_CAP], keep_pw[200] = "", keep_code[200] = "", check[17], text[FILE_CAP];
    if (read_keys(old, sizeof(old)) > 0) {
        for (const char *p = old; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL) {
            size_t l = strcspn(p, "\n");
            char *dst = !strncmp(p, "password ", 9) ? keep_pw : !strncmp(p, "recovery ", 9) ? keep_code : NULL;
            if (dst && l + 2 < sizeof(keep_pw)) {
                memcpy(dst, p, l);
                dst[l] = '\n';
                dst[l + 1] = '\0';
            }
        }
    }
    check_of(s_key, check);
    int n = snprintf(text, sizeof(text),
                     HEADER "\n"
                     "# Almanac's key for private records, wrapped by the password and by the\n"
                     "# recovery code. Without this file sealed records cannot be opened.\n"
                     "check %s\n%s%s",
                     check, pw_line ? pw_line : keep_pw, code_line ? code_line : keep_code);
    hal_fs_mkdir("/sd/PDA");
    s_known_at = 0;
    bool card = fs_write_file(SEAL_KEY_FILE, text, n) == 0;
    bool flash = fs_write_file(SEAL_KEY_COPY, text, n) == 0;
    if (!card) {
        LOG_W(TAG, "could not write %s", SEAL_KEY_FILE);
    }
    return card || flash;
}

static void new_code(char code[SEAL_CODE_LEN + 1])
{
    for (int i = 0; i < SEAL_CODE_LEN; i++) {
        uint8_t b;
        do {
            crypto_random(&b, 1);
        } while (b >= 240); /* 240 = 10 × 24: no letter more likely than another */
        code[i] = CODE_ABC[b % 24];
    }
    code[SEAL_CODE_LEN] = '\0';
}

bool seal_enable(const char *pw, char code_out[SEAL_CODE_LEN + 1])
{
    uint8_t key[32];
    char pw_line[200], code_line[200];
    crypto_random(key, sizeof(key));
    s_turning_off = false;
    hal_fs_remove(SEAL_KEY_FILE); /* nothing kept from an older key */
    hal_fs_remove(SEAL_KEY_COPY);
    s_ready = false;
    have_key(key);
    crypto_wipe(key, sizeof(key));
    new_code(code_out);
    wrap_line("password", pw, strlen(pw), SEAL_PW_ROUNDS, pw_line, sizeof(pw_line));
    wrap_line("recovery", code_out, SEAL_CODE_LEN, SEAL_CODE_ROUNDS, code_line, sizeof(code_line));
    if (!write_keys(pw_line, code_line)) {
        seal_forget();
        return false;
    }
    hal_fs_remove(SEAL_FINGER_FILE);
    LOG_I(TAG, "encryption on");
    return true;
}

bool seal_rewrap_password(const char *pw)
{
    if (!s_ready) {
        return false;
    }
    char line[200];
    wrap_line("password", pw, strlen(pw), SEAL_PW_ROUNDS, line, sizeof(line));
    return write_keys(line, NULL);
}

bool seal_new_code(char code_out[SEAL_CODE_LEN + 1])
{
    if (!s_ready) {
        return false;
    }
    char line[200];
    new_code(code_out);
    wrap_line("recovery", code_out, SEAL_CODE_LEN, SEAL_CODE_ROUNDS, line, sizeof(line));
    return write_keys(NULL, line);
}

void seal_begin_off(void)
{
    s_turning_off = true;
}

void seal_cancel_off(void)
{
    s_turning_off = false;
}

void seal_disable(void)
{
    s_turning_off = false;
    s_known_at = 0;
    hal_fs_remove(SEAL_KEY_FILE);
    hal_fs_remove(SEAL_KEY_COPY);
    hal_fs_remove(SEAL_FINGER_FILE);
    seal_forget();
    LOG_I(TAG, "encryption off");
}

void seal_finger_paired(const uint8_t fkey[32])
{
    if (!s_ready) {
        hal_fs_remove(SEAL_FINGER_FILE); /* made for another reader's secret */
        return;
    }
    uint8_t wrap[WRAP_LEN];
    char w[2 * WRAP_LEN + 1], text[200];
    crypto_random(wrap, 12);
    crypto_gcm_seal(fkey, wrap, "finger", 6, s_key, 32, wrap + 12, wrap + 44);
    hex(wrap, WRAP_LEN, w);
    int n = snprintf(text, sizeof(text), "finger %s\n", w);
    fs_write_file(SEAL_FINGER_FILE, text, n);
}

void seal_finger_forget(void)
{
    hal_fs_remove(SEAL_FINGER_FILE);
}

bool seal_has_finger(void)
{
    return fs_exists(SEAL_FINGER_FILE);
}

void seal_format_code(const char *code, char *out, size_t cap)
{
    size_t o = 0;
    for (int i = 0; code[i] && o + 2 < cap; i++) {
        if (i && i % 4 == 0) {
            out[o++] = '-';
        }
        out[o++] = code[i];
    }
    out[o] = '\0';
}
