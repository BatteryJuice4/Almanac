/*
 * jreading.c — the reading of a Japanese word in a text (jreading.h). Untested on hardware.
 *
 * The sentence around the byte (to 。！？, a line end or about 180 bytes either way) is cut into
 * words by os/jmorph.c, as Read Aloud does; the word holding the byte gives its reading (field 8
 * of Open JTalk's dictionary, in katakana, shown in hiragana) and its dictionary form (field 7).
 */
#include "os/jreading.h"

#include <string.h>

#include "hal.h"
#include "os/jmorph.h"
#include "os/os.h"
#include "os/speech.h"

#define TAG    "jreading"
#define SIDE   180 /* bytes looked at either side of the word */
#define JR_DIC SPEECH_DIR "/ja-JP_dic.bin"
/* A kept dictionary's cache: 384 pages (768 KB) read the card about half as often for a new
 * sentence as jm_open's 96, and hardly at all for one looked at before (measured 2026-12-31:
 * 100-170 pages read a sentence, 15 again); JR_LEAVE stays free for the app. */
#define JR_KEEP_PAGES 384u
#define JR_LEAVE      (640u * 1024u) /* (Reader: a book's conversion takes 480 KB) */

/* The code point at t[0..n), its bytes in *len. */
static unsigned cp_at(const char *t, int n, int *len)
{
    const unsigned char *u = (const unsigned char *)t;
    if (n >= 3 && (u[0] & 0xF0) == 0xE0 && (u[1] & 0xC0) == 0x80 && (u[2] & 0xC0) == 0x80) {
        *len = 3;
        return (u[0] & 0x0Fu) << 12 | (u[1] & 0x3Fu) << 6 | (u[2] & 0x3Fu);
    }
    if (n >= 2 && (u[0] & 0xE0) == 0xC0 && (u[1] & 0xC0) == 0x80) {
        *len = 2;
        return (u[0] & 0x1Fu) << 6 | (u[1] & 0x3Fu);
    }
    if (n >= 4 && (u[0] & 0xF8) == 0xF0) {
        *len = 4;
        return 0x10000; /* (none of them Japanese here) */
    }
    *len = 1;
    return u[0];
}

static bool kanji_cp(unsigned c);

static bool japanese_cp(unsigned c)
{
    return (c >= 0x3041 && c <= 0x30FF) || (c >= 0x3400 && c <= 0x4DBF) ||
           (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0xFF66 && c <= 0xFF9F) || c == 0x3005; /* 々 */
}

/* Back to the start of the character holding byte i. */
static int char_start(const char *t, int i)
{
    while (i > 0 && ((unsigned char)t[i] & 0xC0) == 0x80) {
        i--;
    }
    return i;
}

static bool has_kanji(const char *s)
{
    for (int i = 0, n = (int)strlen(s); i < n;) {
        int len;
        if (kanji_cp(cp_at(s + i, n - i, &len))) {
            return true;
        }
        i += len;
    }
    return false;
}

bool jr_is_japanese(const char *text, int n, int at)
{
    if (at < 0 || at >= n) {
        return false;
    }
    at = char_start(text, at);
    int len;
    return japanese_cp(cp_at(text + at, n - at, &len));
}

static bool kanji_cp(unsigned c)
{
    return (c >= 0x3400 && c <= 0x4DBF) || (c >= 0x4E00 && c <= 0x9FFF) ||
           (c >= 0xF900 && c <= 0xFAFF) || c == 0x3005;
}

bool jr_near_kanji(const char *text, int n, int at)
{
    if (at < 0 || at >= n) {
        return false;
    }
    at = char_start(text, at);
    int len;
    if (kanji_cp(cp_at(text + at, n - at, &len))) {
        return true;
    }
    if (at == 0 || !jr_is_japanese(text, n, at)) {
        return false;
    }
    int p = char_start(text, at - 1);
    return kanji_cp(cp_at(text + p, n - p, &len));
}

static bool ends_sentence(unsigned c)
{
    return c == 0x3002 || c == 0xFF01 || c == 0xFF1F || c == '\n' || c == '\r' || c == '!' ||
           c == '?';
}

/* Field k of a word ("surface,features"); false if it has none or it is "*". */
static bool field(const char *w, int k, char *out, int cap)
{
    for (; k > 0 && w; k--) {
        w = strchr(w, ',');
        w = w ? w + 1 : NULL;
    }
    if (!w) {
        return false;
    }
    int n = 0;
    while (w[n] && w[n] != ',' && n < cap - 1) {
        out[n] = w[n];
        n++;
    }
    out[n] = '\0';
    return n > 0 && strcmp(out, "*") != 0;
}

/* Katakana into hiragana (ア→あ; ー and the rest as they are), in place: both are 3 bytes. */
static void to_hiragana(char *s)
{
    for (int i = 0; s[i];) {
        int len;
        unsigned c = cp_at(s + i, (int)strlen(s + i), &len);
        if (len == 3 && c >= 0x30A1 && c <= 0x30F6) {
            c -= 0x60;
            s[i] = (char)(0xE0 | (c >> 12));
            s[i + 1] = (char)(0x80 | ((c >> 6) & 0x3F));
            s[i + 2] = (char)(0x80 | (c & 0x3F));
        }
        i += len;
    }
}

struct jr {
    jm_t *m;
};

int jr_lookup(jr_t *j, const char *text, int n, int at, jr_word_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!jr_is_japanese(text, n, at)) {
        return JR_NONE;
    }
    at = char_start(text, at);
    /* the sentence around it */
    int a = at, b = at;
    while (a > 0 && at - a < SIDE) {
        int p = char_start(text, a - 1), len;
        if (ends_sentence(cp_at(text + p, n - p, &len))) {
            break;
        }
        a = p;
    }
    while (b < n && b - a < JM_TEXT_MAX - 4) {
        int len;
        unsigned c = cp_at(text + b, n - b, &len);
        if (b + len - a > JM_TEXT_MAX || b - at > SIDE) {
            break;
        }
        b += len;
        if (ends_sentence(c)) {
            break;
        }
    }
    size_t mark = os_app_heap_mark();
    jm_t *m = j ? j->m : NULL;
    if (!m) { /* opened for this look-up only */
        void *mem = os_app_alloc_raw(jm_need());
        if (!mem) {
            return JR_NO_MEMORY;
        }
        int r = jm_open(&m, mem, JR_DIC);
        if (r != JM_OK) {
            os_app_heap_release(mark);
            return r == JM_NO_FILE ? JR_NO_DIC : JR_NONE;
        }
    }
    int r = JR_NONE;
    if (jm_begin(m, text + a, b - a) == JM_OK) {
        int st;
        for (int k = 0; k < 100000 && (st = jm_step(m)) == 1; k++) {
        }
        /* the words' surfaces follow the text, spaces between them skipped */
        int pos = a;
        for (int i = 0; i < jm_words(m); i++) {
            const char *w = jm_word(m, i);
            const char *comma = strchr(w, ',');
            int sl = comma ? (int)(comma - w) : (int)strlen(w);
            while (pos < b && (unsigned char)text[pos] <= ' ') {
                pos++;
            }
            if (sl <= 0 || pos + sl > b || memcmp(text + pos, w, (size_t)sl)) {
                break; /* lost the thread: no answer rather than a wrong one */
            }
            if (at >= pos && at < pos + sl) {
                out->at = pos;
                out->len = sl;
                int cl = sl < (int)sizeof(out->surface) - 1 ? sl : (int)sizeof(out->surface) - 1;
                memcpy(out->surface, w, (size_t)cl);
                out->surface[cl] = '\0';
                if (field(w, 8, out->reading, sizeof(out->reading))) { /* (9 is how it is said) */
                    to_hiragana(out->reading);
                }
                if (field(w, 7, out->base, sizeof(out->base)) &&
                    strcmp(out->base, out->surface) != 0) {
                    /* its dictionary form's reading: looked up on its own */
                    if (jm_begin(m, out->base, (int)strlen(out->base)) == JM_OK) {
                        for (int k = 0; k < 100000 && jm_step(m) == 1; k++) {
                        }
                        if (jm_words(m) == 1 &&
                            field(jm_word(m, 0), 8, out->base_reading, sizeof(out->base_reading))) {
                            to_hiragana(out->base_reading);
                        }
                    }
                } else {
                    out->base[0] = '\0';
                }
                if (!has_kanji(out->surface)) {
                    out->reading[0] = '\0'; /* kana already: nothing to add */
                }
                r = JR_OK;
                break;
            }
            pos += sl;
        }
    }
    if (!j) {
        jm_close(m);
        os_app_heap_release(mark);
    }
    return r;
}

/* ---- A dictionary kept open ---------------------------------------------------------- */

size_t jr_size(size_t avail)
{
    size_t head = (sizeof(struct jr) + 7u) & ~(size_t)7u;
    if (avail < head + JR_LEAVE + jm_need()) {
        return 0;
    }
    uint32_t pages = jm_pages_for(avail - head - JR_LEAVE);
    pages = pages > JR_KEEP_PAGES ? JR_KEEP_PAGES : pages;
    return head + jm_need_cache(pages);
}

int jr_open(jr_t **out, void *mem, size_t size)
{
    *out = NULL;
    size_t head = (sizeof(struct jr) + 7u) & ~(size_t)7u;
    if (!mem || size < head + jm_need()) {
        return JR_NO_MEMORY;
    }
    jr_t *j = mem;
    int r = jm_open_cache(&j->m, (uint8_t *)mem + head, jm_pages_for(size - head), JR_DIC);
    if (r != JM_OK) {
        j->m = NULL;
        return r == JM_NO_FILE ? JR_NO_DIC : JR_NONE;
    }
    *out = j;
    return JR_OK;
}

void jr_close(jr_t *j)
{
    if (j && j->m) {
        jm_close(j->m);
        j->m = NULL;
    }
}
