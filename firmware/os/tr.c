/* tr.c — see tr.h. */
#include "os/tr.h"

#include <string.h>

#include "hal.h"
#include "os/lang.h"

static int s_lang = -1; /* column in the table, -1: English */
void (*tr_log)(const char *s, bool fixed);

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
                s_lang = l;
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
    if (s_lang < 0 || !s || !*s || (s >= tr_text && s < tr_text + tr_text_len)) {
        return s; /* (or translated already) */
    }
    int lo = 0, hi = tr_count;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        int c = strcmp(s, tr_keys[mid]);
        if (c == 0) {
            uint32_t at = tr_at[mid * tr_lang_count + s_lang];
            return at ? tr_text + at : s;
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
    if (tr_log && s && *s && !(s >= tr_text && s < tr_text + tr_text_len)) {
        tr_log(s, hal_is_const(s));
    }
    return !s || !hal_is_const(s) ? s : tr(s);
}
