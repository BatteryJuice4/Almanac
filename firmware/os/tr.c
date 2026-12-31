/* tr.c — see tr.h. */
#include "os/tr.h"

#include <stddef.h>
#include <string.h>

#include "hal.h"
#include "os/inflate.h"
#include "os/lang.h"

static int s_lang = -1; /* column in the table, -1: English */
void (*tr_log)(const char *s, bool fixed);

/* The shown language's block, unpacked (hal_tr_area: the block, then the decoder's state). */
static char *s_text;
static uint32_t s_text_len;
static volatile int s_text_lang = -1; /* the block unpacked, -1: none */
static bool s_unpacking; /* (atomic: one task unpacks, the others get English meanwhile) */

typedef struct {
    const uint8_t *in;
    uint32_t in_n;
    uint8_t *out;
    uint32_t out_n, out_cap;
} unpack_t;

static int unpack_read(void *ctx, uint8_t *buf, int cap)
{
    unpack_t *u = ctx;
    int n = u->in_n < (uint32_t)cap ? (int)u->in_n : cap;
    memcpy(buf, u->in, (size_t)n);
    u->in += n;
    u->in_n -= (uint32_t)n;
    return n;
}

static int unpack_write(void *ctx, const uint8_t *data, int n)
{
    unpack_t *u = ctx;
    if (u->out_n + (uint32_t)n > u->out_cap) {
        return -1;
    }
    memcpy(u->out + u->out_n, data, (size_t)n);
    u->out_n += (uint32_t)n;
    return 0;
}

/* Unpacks language l's block (about 25 KB into 64-120 KB); false: English, then. On the
 * first text asked for, not when the language is chosen, so a start that shows nothing (a
 * background wake) or shows English costs nothing: about 16 ms on the RP2350 (estimate,
 * docs/speed.md; 0.6 ms on the PC). Untested on hardware. */
static bool load_lang(int l)
{
    if (l == s_text_lang) {
        return true;
    }
    if (__atomic_exchange_n(&s_unpacking, true, __ATOMIC_ACQUIRE)) {
        return false; /* another task is at it: this text in English */
    }
    size_t size = 0;
    uint8_t *area = hal_tr_area(&size);
    _Static_assert(TR_TEXT_MAX + sizeof(inflate_t) + 8u <= HAL_TR_AREA_BYTES,
                   "hal_tr_area is too small");
    s_text_lang = -1;
    s_text_len = 0;
    if (!area || size < HAL_TR_AREA_BYTES || tr_text_size[l] > TR_TEXT_MAX) {
        __atomic_store_n(&s_unpacking, false, __ATOMIC_RELEASE);
        return false;
    }
    inflate_t *z = (inflate_t *)(void *)(area + ((TR_TEXT_MAX + 7u) & ~7u));
    unpack_t u = {tr_packed + tr_pack_at[l], tr_pack_at[l + 1] - tr_pack_at[l], area, 0,
                  TR_TEXT_MAX};
    memset(z, 0, offsetof(inflate_t, in));
    z->read = unpack_read;
    z->read_ctx = &u;
    z->write = unpack_write;
    z->write_ctx = &u;
    if (inflate_run(z) != INFLATE_OK || u.out_n != tr_text_size[l] || area[u.out_n - 1] != 0) {
        LOG_W("tr", "%s: the texts did not unpack", tr_langs[l]);
        __atomic_store_n(&s_unpacking, false, __ATOMIC_RELEASE);
        return false;
    }
    s_text = (char *)area;
    s_text_len = u.out_n;
    __atomic_store_n(&s_text_lang, l, __ATOMIC_RELEASE);
    __atomic_store_n(&s_unpacking, false, __ATOMIC_RELEASE);
    return true;
}

bool tr_ours(const char *s)
{
    return s_text_len && s >= s_text && s < s_text + s_text_len;
}

void tr_refresh(void)
{
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    int n = lang_user(tags);
    s_lang = -1;
    for (int i = 0; i < n; i++) {
        size_t k = strcspn(tags[i], "-"); /* "de-CH" reads "de" */
        if (k == 2 && !strncmp(tags[i], "en", 2)) {
            return; /* English comes before any other we have */
        }
        for (int l = 0; l < tr_lang_count; l++) {
            if (!strncmp(tr_langs[l], tags[i], k) && !tr_langs[l][k]) {
                s_lang = l; /* unpacked by the first tr() */
                return;
            }
        }
    }
}

const char *tr_language(void)
{
    return s_lang < 0 ? "en" : tr_langs[s_lang];
}

const char *tr(const char *s)
{
    if (s && *s && hal_keypad() == HAL_KEYPAD_PHONE) {
        s = tr_for_keys(s);
    }
    int l = s_lang; /* (once: another task may change it) */
    if (l < 0 || !s || !*s || tr_ours(s)) {
        return s; /* (or translated already) */
    }
    if (!load_lang(l)) {
        if (!s_unpacking) {
            s_lang = -1; /* no PSRAM, or a broken block: English */
        }
        return s;
    }
    int lo = 0, hi = tr_count;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        int c = strcmp(s, tr_keys[mid]);
        if (c == 0) {
            uint32_t at = tr_at[mid * tr_lang_count + l];
            return at ? s_text + at : s;
        }
        if (c < 0) {
            hi = mid;
        } else {
            lo = mid + 1;
        }
    }
    return s;
}

const char *tr_fixed(const char *s)
{
    if (tr_log && s && *s && !tr_ours(s)) {
        tr_log(s, hal_is_const(s));
    }
    return !s || !hal_is_const(s) ? s : tr(s);
}
