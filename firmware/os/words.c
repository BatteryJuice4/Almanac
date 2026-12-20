/*
 * words.c — word lists for suggestions, spelling correction and handwriting.
 * The list format ("ALWRD" version 1) is described in docs/words.md and tools/mkwords.py.
 */
#include "os/words.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/fs.h"
#include "os/kanji.h"
#include "os/lang.h"
#include "os/shortcuts.h"
#include "ui/textcmp.h"
#include "ui/utf8.h"

#define KEY_MAX   255
#define SCAN_MAX  40000 /* entries looked at for one completion, at most */
#define CP_MAX    32    /* letters of a word that corrections work on */
#define RANK_MINE 200   /* the user's own words rank like common words */
#define SHORT_MIN 150   /* corrections of 3-4 letter words: to common words only */

typedef struct {
    const uint8_t *index, *blocks;
    uint32_t nblocks, index_len, blocks_len;
    const uint8_t **firsts; /* each block's index entry (NULL: walked each time) */
    char name[48];
    int bonus; /* the user's first language's words win ties */
} wl_t;

typedef struct {
    char w[WORDS_MAX];
    uint8_t k[WORDS_MAX]; /* its key (cut at WORDS_MAX bytes) */
    uint8_t kn;
    uint16_t count; /* 2 and more: one of the user's words */
} mine_t;

static const uint8_t *s_builtin;
static uint32_t s_builtin_len;
static wl_t s_lists[WORDS_LISTS_MAX];
static int s_nlists;
static bool s_first_has_list; /* corrections only then (they would mangle other text) */
static bool s_loaded;
static char s_lang[CFG_STR_MAX + 1];
static uint8_t *s_area;
static size_t s_area_size, s_area_used;
static mine_t *s_mine;
static int s_nmine, s_mine_cap;

/* ---- Settings ---------------------------------------------------------------------- */

unsigned words_settings(void)
{
    return (unsigned)cfg_get_int("words", WORDS_DEFAULT);
}

void words_set_settings(unsigned bits)
{
    cfg_set_int("words", (int32_t)bits);
    cfg_save();
}

static const char *s_common = "";

void words_set_common(const char *list)
{
    s_common = list;
}

void words_set_builtin(const uint8_t *data, uint32_t len)
{
    s_builtin = data;
    s_builtin_len = len;
    s_loaded = false;
}

/* ---- Lists --------------------------------------------------------------------------- */

static uint32_t u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void *area_take(size_t n)
{
    n = (n + 7u) & ~(size_t)7u;
    if (!s_area || s_area_used + n > s_area_size) {
        return NULL;
    }
    void *p = s_area + s_area_used;
    s_area_used += n;
    return p;
}

static bool wl_init(wl_t *l, const uint8_t *d, uint32_t len)
{
    if (len < 64 || memcmp(d, "ALWRD\0", 6) != 0 || (d[6] | d[7] << 8) != 1) {
        return false;
    }
    uint32_t io = u32(d + 20), il = u32(d + 24), bo = u32(d + 28), bl = u32(d + 32);
    if (io > len || il > len - io || bo > len || bl > len - bo) {
        return false;
    }
    memset(l, 0, sizeof(*l));
    l->index = d + io;
    l->index_len = il;
    l->blocks = d + bo;
    l->blocks_len = bl;
    l->nblocks = u32(d + 16);
    /* each block's index entry, checked */
    const uint8_t **firsts = area_take(l->nblocks * sizeof(*firsts));
    uint32_t at = 0;
    for (uint32_t b = 0; b < l->nblocks; b++) {
        if (at + 5 > il || at + 5 + l->index[at + 4] > il || u32(l->index + at) > bl) {
            return false;
        }
        if (firsts) {
            firsts[b] = l->index + at;
        }
        at += 5u + l->index[at + 4];
    }
    l->firsts = firsts;
    return true;
}

/* Block b's index entry. */
static const uint8_t *first_of(const wl_t *l, uint32_t b)
{
    if (l->firsts) {
        return l->firsts[b];
    }
    uint32_t at = 0;
    while (b--) {
        at += 5u + l->index[at + 4];
    }
    return l->index + at;
}

static int keycmp(const uint8_t *a, int an, const uint8_t *b, int bn)
{
    int c = memcmp(a, b, (size_t)(an < bn ? an : bn));
    return c ? c : an - bn;
}

/* The last block whose first key is before k (0 if none): every entry >= k is after it. */
static uint32_t start_block(const wl_t *l, const uint8_t *k, int kn)
{
    uint32_t lo = 0, hi = l->nblocks;
    while (hi - lo > 1) {
        uint32_t mid = (lo + hi) / 2;
        const uint8_t *e = first_of(l, mid);
        if (keycmp(e + 5, e[4], k, kn) < 0) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

typedef struct {
    const wl_t *l;
    uint32_t block;
    const uint8_t *p, *end;
    uint8_t key[KEY_MAX + 1];
    int klen, rank, wlen;
    const uint8_t *word;
} it_t;

static bool it_block(it_t *it, uint32_t b)
{
    if (b >= it->l->nblocks) {
        return false;
    }
    uint32_t off = u32(first_of(it->l, b));
    uint32_t end = b + 1 < it->l->nblocks ? u32(first_of(it->l, b + 1)) : it->l->blocks_len;
    if (end > it->l->blocks_len || end < off) {
        return false;
    }
    it->block = b;
    it->p = it->l->blocks + off;
    it->end = it->l->blocks + end;
    it->klen = 0;
    return true;
}

static bool it_start(it_t *it, const wl_t *l, const uint8_t *k, int kn)
{
    it->l = l;
    return l->nblocks > 0 && it_block(it, start_block(l, k, kn));
}

static bool it_next(it_t *it)
{
    while (it->p >= it->end) {
        if (!it_block(it, it->block + 1)) {
            return false;
        }
    }
    const uint8_t *p = it->p;
    if (p + 2 > it->end) {
        return false;
    }
    int shared = p[0], rest = p[1];
    if (shared > it->klen || p + 4 + rest > it->end) {
        return false;
    }
    memcpy(it->key + shared, p + 2, (size_t)rest);
    it->klen = shared + rest;
    p += 2 + rest;
    it->rank = *p++;
    int wl = *p++;
    if (wl) {
        if (p + wl > it->end) {
            return false;
        }
        it->word = p;
        it->wlen = wl;
        p += wl;
    } else {
        it->word = it->key;
        it->wlen = it->klen;
    }
    it->p = p;
    return true;
}

static it_t s_it; /* one walk at a time: the lookups below share it (SRAM) */

/* ---- Folding and case ------------------------------------------------------------------ */

static int fold_key(const char *s, int n, uint8_t *out)
{
    int k = 0;
    for (int i = 0; i < n;) {
        int len;
        uint32_t cp = utf8_decode(s + i, n - i, &len);
        i += len > 0 ? len : 1;
        uint32_t f[2];
        int m = ui_char_fold(cp, f);
        for (int j = 0; j < m; j++) {
            char b[4];
            int bl = utf8_encode(f[j], b);
            if (k + bl > KEY_MAX) {
                return k;
            }
            memcpy(out + k, b, (size_t)bl);
            k += bl;
        }
    }
    return k;
}

static int clen(const char *s, int n)
{
    return n < 0 ? (int)strlen(s) : n;
}

/* Whether s is a word these features work on: letters and apostrophes only. */
static bool wordlike(const char *s, int n, int *letters)
{
    int c = 0;
    for (int i = 0; i < n;) {
        int len;
        uint32_t cp = utf8_decode(s + i, n - i, &len);
        i += len > 0 ? len : 1;
        if (utf8_is_letter(cp)) {
            c++;
        } else if (cp != '\'' && cp != 0x2019) {
            return false;
        }
    }
    *letters = c;
    return c > 0;
}

/* word (wn bytes) in typed's case into out: typed in capitals (two letters or more): all
 * capitals; a capital first: the first letter capital; else as written. */
static int apply_case(const char *typed, int tn, const uint8_t *word, int wn, char *out, int cap)
{
    int letters = 0, upper = 0;
    bool first_upper = false;
    for (int i = 0; i < tn;) {
        int len;
        uint32_t cp = utf8_decode(typed + i, tn - i, &len);
        i += len > 0 ? len : 1;
        if (utf8_is_letter(cp)) {
            bool up = utf8_lower(cp) != cp;
            first_upper = letters == 0 ? up : first_upper;
            letters++;
            upper += up;
        }
    }
    bool all = letters >= 2 && upper == letters;
    int k = 0;
    bool first = true;
    for (int i = 0; i < wn;) {
        int len;
        uint32_t cp = utf8_decode((const char *)word + i, wn - i, &len);
        i += len > 0 ? len : 1;
        if (utf8_is_letter(cp) && (all || (first && first_upper))) {
            cp = utf8_upper(cp);
        }
        first = first && !utf8_is_letter(cp);
        char b[4];
        int bl = utf8_encode(cp, b);
        if (k + bl >= cap) {
            break;
        }
        memcpy(out + k, b, (size_t)bl);
        k += bl;
    }
    out[k] = '\0';
    return k;
}

/* ---- Loading ---------------------------------------------------------------------------- */

static void mine_key(mine_t *m)
{
    uint8_t k[KEY_MAX + 1];
    int kn = fold_key(m->w, (int)strlen(m->w), k);
    m->kn = (uint8_t)(kn > WORDS_MAX ? WORDS_MAX : kn);
    memcpy(m->k, k, m->kn);
}

static void mine_load(void)
{
    s_nmine = 0;
    s_mine_cap = 0;
    s_mine = area_take(WORDS_MINE_MAX * sizeof(mine_t));
    if (!s_mine) {
        return;
    }
    s_mine_cap = WORDS_MINE_MAX;
    fs_reader_t r;
    if (fs_reader_open(&r, WORDS_MINE) != 0) {
        return;
    }
    char line[WORDS_MAX + 16];
    int n;
    while ((n = fs_reader_line(&r, line, sizeof(line))) >= 0 && s_nmine < s_mine_cap) {
        char *tab = strchr(line, '\t');
        int count = tab ? (int)strtol(tab + 1, NULL, 10) : 2;
        int wn = tab ? (int)(tab - line) : n;
        int letters;
        if (wn <= 0 || wn >= WORDS_MAX || !wordlike(line, wn, &letters)) {
            continue;
        }
        memcpy(s_mine[s_nmine].w, line, (size_t)wn);
        s_mine[s_nmine].w[wn] = '\0';
        mine_key(&s_mine[s_nmine]);
        s_mine[s_nmine++].count = (uint16_t)(count < 2 ? 2 : count > 60000 ? 60000 : count);
    }
    fs_reader_close(&r);
}

static char (*s_picked)[WORDS_MAX]; /* the oldest first */
static int s_npicked;

static void picked_load(void)
{
    s_npicked = 0;
    s_picked = area_take(WORDS_PICKS * sizeof(*s_picked));
    fs_reader_t r;
    if (!s_picked || fs_reader_open(&r, WORDS_PICKED) != 0) {
        return;
    }
    int n;
    while (s_npicked < WORDS_PICKS &&
           (n = fs_reader_line(&r, s_picked[s_npicked], WORDS_MAX)) >= 0) {
        s_npicked += n > 0;
    }
    fs_reader_close(&r);
}

static void mine_save(void)
{
    fs_mkdirs(WORDS_PATH_DIR);
    fs_writer_t w;
    if (fs_writer_open(&w, WORDS_MINE) != 0) {
        return;
    }
    for (int i = 0; i < s_nmine; i++) {
        if (s_mine[i].count >= 2) {
            fs_writer_printf(&w, "%s\t%u\n", s_mine[i].w, (unsigned)s_mine[i].count);
        }
    }
    fs_writer_commit(&w);
}

/* A card list for tag, read into the area; false if there is none or it does not fit. */
static bool load_card(wl_t *l, const char *tag)
{
    char path[HAL_FS_PATH_MAX];
    snprintf(path, sizeof(path), WORDS_PATH_DIR "/%s.words", tag);
    hal_fs_entry_t st;
    if (hal_fs_stat(path, &st) != 0 || st.size < 64) {
        return false;
    }
    size_t used = s_area_used;
    uint8_t *buf = area_take(st.size);
    if (!buf) {
        return false;
    }
    int fd = hal_fs_open(path, HAL_FS_READ);
    uint32_t got = 0;
    while (fd >= 0 && got < st.size) {
        int n = hal_fs_read(fd, buf + got, (int)(st.size - got));
        if (n <= 0) {
            break;
        }
        got += (uint32_t)n;
    }
    if (fd >= 0) {
        hal_fs_close(fd);
    }
    if (got != st.size || !wl_init(l, buf, got)) {
        s_area_used = used;
        return false;
    }
    const lang_info_t *li = lang_info(tag);
    snprintf(l->name, sizeof(l->name), "%s (%s.words)", li ? li->name : tag, tag);
    return true;
}

static void load(void)
{
    s_loaded = true;
    s_nlists = 0;
    s_first_has_list = false;
    s_area_used = 0;
    s_area = hal_words_area(&s_area_size);
    snprintf(s_lang, sizeof(s_lang), "%s", cfg_get_str("lang", "en"));
    mine_load();
    picked_load();
    shortcuts_load(area_take(SHORTCUTS_BYTES));
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    int n = lang_user(tags);
    bool builtin_used = false;
    char seen[LANG_MAX][LANG_TAG_MAX + 1];
    int nseen = 0;
    for (int i = 0; i < n && s_nlists < WORDS_LISTS_MAX; i++) {
        char lang[LANG_TAG_MAX + 1];
        memcpy(lang, tags[i], sizeof(lang)); /* the plain language: "de" of "de-CH" */
        lang[LANG_TAG_MAX] = '\0';
        lang[strcspn(lang, "-_")] = '\0';
        bool dup = false;
        for (int j = 0; j < nseen; j++) {
            dup = dup || strcmp(seen[j], lang) == 0;
        }
        if (dup) {
            continue; /* "en-GB" after "en": the same list */
        }
        snprintf(seen[nseen++], sizeof(seen[0]), "%s", lang);
        wl_t *l = &s_lists[s_nlists];
        bool ok = load_card(l, tags[i]) || (strcmp(tags[i], lang) != 0 && load_card(l, lang));
        if (!ok && strcmp(lang, "en") == 0 && s_builtin && !builtin_used &&
            wl_init(l, s_builtin, s_builtin_len)) {
            snprintf(l->name, sizeof(l->name), "English (built in)");
            builtin_used = ok = true;
        }
        if (ok) {
            l->bonus = (n - i) * 4;
            s_first_has_list = s_first_has_list || i == 0;
            s_nlists++;
        }
    }
}

static void ensure(void)
{
    if (!s_loaded || strcmp(s_lang, cfg_get_str("lang", "en")) != 0) {
        load();
    }
}

void words_reload(void)
{
    s_loaded = false;
    ensure();
}

void words_ready(void)
{
    ensure();
}

int words_describe(char lines[][48], int max)
{
    ensure();
    int k = 0;
    for (int i = 0; i < s_nlists && k < max; i++) {
        snprintf(lines[k++], 48, "%s", s_lists[i].name);
    }
    char tags[LANG_MAX][LANG_TAG_MAX + 1];
    int n = lang_user(tags);
    for (int i = 0; i < n && k < max; i++) {
        char lang[LANG_TAG_MAX + 1];
        memcpy(lang, tags[i], sizeof(lang)); /* the plain language: "de" of "de-CH" */
        lang[LANG_TAG_MAX] = '\0';
        lang[strcspn(lang, "-_")] = '\0';
        bool have = strcmp(lang, "en") == 0 && s_builtin;
        for (int j = 0; j < s_nlists; j++) {
            char t[LANG_TAG_MAX + 8];
            snprintf(t, sizeof(t), "(%s", lang);
            have = have || strstr(s_lists[j].name, t) != NULL;
        }
        if (!have && strcmp(lang, "ja") == 0 && kanji_ready()) {
            snprintf(lines[k++], 48, "日本語 (ja.kanji)");
            continue;
        }
        if (!have) {
            const lang_info_t *li = lang_info(tags[i]);
            snprintf(lines[k++], 48, "%.38s: no list", li ? li->name : tags[i]);
        }
    }
    return k;
}

/* ---- Looking up ------------------------------------------------------------------------- */

typedef struct {
    int score;
    char w[WORDS_MAX];
    int wn;
} best_t;

static void consider(best_t *b, int score, const uint8_t *w, int wn)
{
    if (score > b->score && wn < WORDS_MAX) {
        b->score = score;
        memcpy(b->w, w, (size_t)wn);
        b->w[wn] = '\0';
        b->wn = wn;
    }
}

/* The user's word with key k, or -1. */
static int mine_find(const uint8_t *k, int kn)
{
    kn = kn > WORDS_MAX ? WORDS_MAX : kn;
    for (int i = 0; i < s_nmine; i++) {
        if (s_mine[i].kn == kn && memcmp(s_mine[i].k, k, (size_t)kn) == 0) {
            return i;
        }
    }
    return -1;
}

/* Whether typed w (same key) is the list's word as written, with accents left off, or
 * capitalised or in capitals: every capital of the word is a capital in w ("paris" is not
 * "Paris", "cafe" is "café"). */
static bool case_fits(const char *w, int wn, const uint8_t *word, int wl)
{
    int i = 0, j = 0;
    while (i < wn && j < wl) {
        int a, b;
        uint32_t t = utf8_decode(w + i, wn - i, &a),
                 e = utf8_decode((const char *)word + j, wl - j, &b);
        i += a > 0 ? a : 1;
        j += b > 0 ? b : 1;
        if (utf8_lower(e) != e && utf8_lower(t) == t) {
            return false; /* a capital typed small */
        }
    }
    if (i < wn || j < wl) { /* not letter for letter (ß for ss): exactly, or in w's case */
        char cased[WORDS_MAX];
        int cn = apply_case(w, wn, word, wl, cased, sizeof(cased));
        return cn == wn && memcmp(cased, w, (size_t)wn) == 0;
    }
    return true;
}

/* Entries with key k: the best of rank >= min_rank into b (score: rank + the list's
 * bonus); *exact (may be NULL) is set if w is one of them as written or in a known case. */
static void lookup(const uint8_t *k, int kn, int min_rank, best_t *b, const char *w, int wn,
                   bool *exact)
{
    for (int i = 0; i < s_nlists; i++) {
        if (!it_start(&s_it, &s_lists[i], k, kn)) {
            continue;
        }
        while (it_next(&s_it)) {
            int c = keycmp(s_it.key, s_it.klen, k, kn);
            if (c > 0) {
                break;
            }
            if (c < 0) {
                continue;
            }
            if (exact && w && case_fits(w, wn, s_it.word, s_it.wlen)) {
                *exact = true;
            }
            if (b && s_it.rank >= min_rank) {
                consider(b, s_it.rank + s_lists[i].bonus, s_it.word, s_it.wlen);
            }
        }
    }
}

static bool known_n(const char *w, int n)
{
    uint8_t k[KEY_MAX + 1];
    int kn = fold_key(w, n, k);
    if (kn == 0) {
        return false;
    }
    int m = mine_find(k, kn);
    if (m >= 0 && s_mine[m].count >= 2) {
        return true;
    }
    bool exact = false;
    lookup(k, kn, 1, NULL, w, n, &exact);
    if (exact) {
        return true;
    }
    if (n > 2 && w[n - 1] == 's' && w[n - 2] == '\'') {
        return known_n(w, n - 2); /* dog's */
    }
    if (n > 4 && w[n - 1] == 's' && memcmp(w + n - 4, "\xe2\x80\x99", 3) == 0) {
        return known_n(w, n - 4); /* dog’s */
    }
    return false;
}

bool words_known(const char *w, int n)
{
    ensure();
    n = clen(w, n);
    return s_nlists == 0 || known_n(w, n);
}

bool words_prefix_known(const char *p, int n)
{
    ensure();
    n = clen(p, n);
    uint8_t k[KEY_MAX + 1];
    int kn = fold_key(p, n, k);
    if (kn == 0 || s_nlists == 0) {
        return true;
    }
    for (int i = 0; i < s_nlists; i++) {
        if (!it_start(&s_it, &s_lists[i], k, kn)) {
            continue;
        }
        while (it_next(&s_it)) {
            if (s_it.klen >= kn && memcmp(s_it.key, k, (size_t)kn) == 0) {
                return true;
            }
            if (keycmp(s_it.key, s_it.klen, k, kn) > 0) {
                break;
            }
        }
    }
    for (int i = 0; i < s_nmine; i++) {
        const uint8_t *mk = s_mine[i].k;
        int mn = s_mine[i].kn;
        if (s_mine[i].count >= 2 && mn >= kn && memcmp(mk, k, (size_t)kn) == 0) {
            return true;
        }
    }
    return false;
}

int words_complete(const char *typed, int n, char *out, int cap)
{
    ensure();
    n = clen(typed, n);
    int letters;
    if (s_nlists == 0 && s_nmine == 0) {
        return 0;
    }
    if (!wordlike(typed, n, &letters) || known_n(typed, n)) {
        return 0; /* a word already: the user may well mean it */
    }
    uint8_t k[KEY_MAX + 1];
    int kn = fold_key(typed, n, k);
    best_t longer = {0};
    for (int i = 0; i < s_nlists; i++) {
        if (!it_start(&s_it, &s_lists[i], k, kn)) {
            continue;
        }
        for (int seen = 0; seen < SCAN_MAX && it_next(&s_it); seen++) {
            if (s_it.klen > kn && memcmp(s_it.key, k, (size_t)kn) == 0) {
                consider(&longer, s_it.rank + s_lists[i].bonus, s_it.word, s_it.wlen);
            } else if (keycmp(s_it.key, s_it.klen, k, kn) > 0) {
                break;
            }
        }
    }
    for (int i = 0; i < s_nmine; i++) {
        const uint8_t *mk = s_mine[i].k;
        int mn = s_mine[i].kn;
        if (s_mine[i].count >= 2 && mn > kn && memcmp(mk, k, (size_t)kn) == 0) {
            int c = s_mine[i].count;
            consider(&longer, RANK_MINE + (c > 50 ? 50 : c), (const uint8_t *)s_mine[i].w,
                     (int)strlen(s_mine[i].w));
        }
    }
    if (longer.score == 0) {
        return 0;
    }
    return apply_case(typed, n, (const uint8_t *)longer.w, longer.wn, out, cap);
}

/* The alphabet a key's letters come from, for corrections: Latin, Greek or Cyrillic. */
static int alphabet(uint32_t first, uint32_t *out)
{
    int n = 0;
    if (first >= 0x3B1 && first <= 0x3C9) {
        for (uint32_t c = 0x3B1; c <= 0x3C9; c++) {
            if (c != 0x3C2) {
                out[n++] = c;
            }
        }
    } else if (first >= 0x400 && first <= 0x4FF) {
        for (uint32_t c = 0x430; c <= 0x44F; c++) {
            out[n++] = c;
        }
        static const uint16_t more[] = {0x454, 0x456, 0x458, 0x459, 0x45A,
                                        0x452, 0x45B, 0x45F, 0x455, 0x491};
        for (unsigned i = 0; i < sizeof(more) / sizeof(more[0]); i++) {
            out[n++] = more[i];
        }
    } else {
        for (uint32_t c = 'a'; c <= 'z'; c++) {
            out[n++] = c;
        }
        out[n++] = '\'';
    }
    return n;
}

static int encode_cps(const uint32_t *cp, int n, uint8_t *out)
{
    int k = 0;
    for (int i = 0; i < n; i++) {
        char b[4];
        int bl = utf8_encode(cp[i], b);
        if (k + bl > KEY_MAX) {
            break;
        }
        memcpy(out + k, b, (size_t)bl);
        k += bl;
    }
    return k;
}

/* Candidate key cand (cn code points): looked up into b. */
static void try_cand(const uint32_t *cand, int cn, int min_rank, best_t *b)
{
    uint8_t k[KEY_MAX + 1];
    int kn = encode_cps(cand, cn, k);
    lookup(k, kn, min_rank, b, NULL, 0, NULL);
    int m = mine_find(k, kn);
    if (m >= 0 && s_mine[m].count >= 2) {
        consider(b, RANK_MINE, (const uint8_t *)s_mine[m].w, (int)strlen(s_mine[m].w));
    }
}

int words_correct(const char *w, int n, char *out, int cap)
{
    ensure();
    n = clen(w, n);
    int letters;
    if (s_nlists == 0 || !s_first_has_list || !wordlike(w, n, &letters) || letters < 3) {
        return 0;
    }
    if (known_n(w, n)) {
        return 0;
    }
    uint8_t k[KEY_MAX + 1];
    int kn = fold_key(w, n, k);
    /* only the case or accents differ: "paris" -> "Paris", "ecole" -> "école" */
    best_t b = {0};
    lookup(k, kn, 1, &b, NULL, 0, NULL);
    if (b.score == 0) {
        uint32_t cp[CP_MAX + 1], cand[CP_MAX + 2], abc[48];
        int c = 0;
        for (int i = 0; i < kn && c < CP_MAX + 1;) {
            int len;
            cp[c++] = utf8_decode((const char *)k + i, kn - i, &len);
            i += len > 0 ? len : 1;
        }
        if (c > CP_MAX) {
            return 0;
        }
        int na = alphabet(cp[0], abc);
        int min_rank = c <= 4 ? SHORT_MIN : 1;
        for (int i = 0; i < c; i++) { /* a letter left out */
            int m = 0;
            for (int j = 0; j < c; j++) {
                if (j != i) {
                    cand[m++] = cp[j];
                }
            }
            try_cand(cand, m, min_rank, &b);
        }
        for (int i = 0; i + 1 < c; i++) { /* two swapped */
            memcpy(cand, cp, (size_t)c * sizeof(cp[0]));
            cand[i] = cp[i + 1];
            cand[i + 1] = cp[i];
            try_cand(cand, c, min_rank, &b);
        }
        for (int i = 0; i < c; i++) { /* one changed */
            memcpy(cand, cp, (size_t)c * sizeof(cp[0]));
            for (int a = 0; a < na; a++) {
                if (abc[a] != cp[i]) {
                    cand[i] = abc[a];
                    try_cand(cand, c, min_rank, &b);
                }
            }
        }
        for (int i = 0; i <= c; i++) { /* one added */
            for (int a = 0; a < na; a++) {
                int m = 0;
                for (int j = 0; j < i; j++) {
                    cand[m++] = cp[j];
                }
                cand[m++] = abc[a];
                for (int j = i; j < c; j++) {
                    cand[m++] = cp[j];
                }
                try_cand(cand, m, min_rank, &b);
            }
        }
    }
    if (b.score == 0) {
        return 0;
    }
    return apply_case(w, n, (const uint8_t *)b.w, b.wn, out, cap);
}

/* ---- The user's words ------------------------------------------------------------------- */

void words_learn(const char *w, int n, bool now)
{
    ensure();
    n = clen(w, n);
    int letters;
    if ((!now && !(words_settings() & WORDS_LEARN)) || !s_mine || n >= WORDS_MAX ||
        !wordlike(w, n, &letters) || letters < 2) {
        return;
    }
    uint8_t k[KEY_MAX + 1];
    int kn = fold_key(w, n, k);
    int m = mine_find(k, kn);
    if (m < 0) {
        bool exact = false;
        lookup(k, kn, 1, NULL, w, n, &exact);
        if (exact || s_nmine >= s_mine_cap) {
            return; /* a list's word already, or no room */
        }
        m = s_nmine++;
        memcpy(s_mine[m].w, w, (size_t)n);
        s_mine[m].w[n] = '\0';
        mine_key(&s_mine[m]);
        s_mine[m].count = 0;
    }
    uint16_t was = s_mine[m].count;
    s_mine[m].count = (uint16_t)(now && was < 2 ? 2 : was < 60000 ? was + 1 : was);
    if (was < 2 && s_mine[m].count >= 2) {
        mine_save(); /* a new word of the user's: kept at once */
    }
}

int words_mine_count(void)
{
    ensure();
    int c = 0;
    for (int i = 0; i < s_nmine; i++) {
        c += s_mine[i].count >= 2;
    }
    return c;
}

const char *words_mine_word(int i)
{
    ensure();
    for (int j = 0; j < s_nmine; j++) {
        if (s_mine[j].count >= 2 && i-- == 0) {
            return s_mine[j].w;
        }
    }
    return NULL;
}

bool words_forget(const char *w)
{
    ensure();
    for (int i = 0; i < s_nmine; i++) {
        if (strcmp(s_mine[i].w, w) == 0) {
            memmove(&s_mine[i], &s_mine[i + 1], (size_t)(s_nmine - i - 1) * sizeof(mine_t));
            s_nmine--;
            mine_save();
            return true;
        }
    }
    return false;
}

/* ---- Number keys ------------------------------------------------------------------------- */

int words_key_digit(uint32_t cp)
{
    static const char latin[] = "22233344455566677778889999";
    static const char greek[] = "2223334445556667777888999"; /* α..ω, ς beside σ */
    static const char cyrillic[] = "22223334444555566667777888899999"; /* а..я */
    if (cp >= 'a' && cp <= 'z') {
        return latin[cp - 'a'];
    }
    if (cp >= 0x3B1 && cp <= 0x3C9) {
        return greek[cp - 0x3B1];
    }
    if (cp >= 0x430 && cp <= 0x44F) {
        return cyrillic[cp - 0x430];
    }
    switch (cp) {
    case 0x491: /* ґ */
        return '2';
    case 0x451: /* ё */
    case 0x454: /* є */
        return '3';
    case 0x456: /* і */
    case 0x457: /* ї */
        return '4';
    case '\'':
    case 0x2019:
        return '1';
    default:
        return 0;
    }
}

/* How far the folded key k goes with the keys pressed: -1 if it is not on them, 0 if it ends
 * with the last one, else 1 (a longer word). *cut: letters of it that the keys stand for. */
static int keys_fit(const uint8_t *k, int kn, const char *keys, int n, int *cut)
{
    int at = 0, letters = 0;
    *cut = -1;
    for (int i = 0; i < kn;) {
        int len = 1;
        uint32_t cp = k[i] < 0x80 ? k[i] : utf8_decode((const char *)k + i, kn - i, &len);
        i += len > 0 ? len : 1;
        int d = words_key_digit(cp);
        if (at == n) {
            return 1;
        }
        if (d == keys[at] && d) {
            at++;
        } else if (d != '1') { /* an apostrophe may be left out */
            return -1;
        }
        letters++;
        *cut = letters;
    }
    return at == n ? 0 : -1;
}

typedef struct {
    char (*out)[WORDS_MAX];
    int *score;
    int n, max;
} cands_t;

#define KEYS_MAX 16 /* candidates at most */

static void cand_add(cands_t *c, int score, const uint8_t *w, int wn)
{
    if (wn >= WORDS_MAX) {
        return;
    }
    int i = 0;
    while (i < c->n && (strncmp(c->out[i], (const char *)w, (size_t)wn) || c->out[i][wn])) {
        i++;
    }
    if (i < c->n) { /* in two lists: the better place */
        if (score <= c->score[i]) {
            return;
        }
    } else if (c->n < c->max) {
        c->n++;
    } else if (score <= c->score[--i]) {
        return;
    }
    for (; i > 0 && c->score[i - 1] < score; i--) {
        memcpy(c->out[i], c->out[i - 1], WORDS_MAX);
        c->score[i] = c->score[i - 1];
    }
    memcpy(c->out[i], w, (size_t)wn);
    c->out[i][wn] = '\0';
    c->score[i] = score;
}

/* Where w comes among words with the same keys: picked before, common, else its rank. */
static int key_score(const char *w, int wn, int rank)
{
    for (int i = s_npicked - 1; i >= 0; i--) {
        if (!strncmp(s_picked[i], w, (size_t)wn) && !s_picked[i][wn]) {
            return 100000 + i;
        }
    }
    for (const char *p = s_common; *p;) {
        const char *e = strchr(p, ' ');
        if (!e) {
            break;
        }
        if (e - p == wn && !memcmp(p, w, (size_t)wn)) {
            return 50000 - (int)(p - s_common);
        }
        p = e + 1;
    }
    return rank;
}

/* The words on the keys in every list: exact ones into c, or the best longer one into b. */
static void keys_scan(const char *keys, int n, cands_t *c, best_t *b)
{
    int cut;
    for (int i = 0; i < s_nlists; i++) {
        const wl_t *l = &s_lists[i];
        s_it.l = l;
        for (uint32_t bl = 0; bl < l->nblocks; bl++) {
            const uint8_t *e = first_of(l, bl);
            if (bl + 1 < l->nblocks) { /* what its words all begin with is not on the keys */
                const uint8_t *e2 = first_of(l, bl + 1);
                int same = 0;
                while (same < e[4] && same < e2[4] && e[5 + same] == e2[5 + same]) {
                    same++;
                }
                while (same > 0 && (e[5 + same - 1] & 0x80)) { /* not half a letter */
                    same--;
                }
                int at = 0;
                bool off = false;
                for (int j = 0; j < same && at < n && !off; j++) {
                    int d = e[5 + j] < 0x80 ? words_key_digit(e[5 + j]) : '1';
                    if (e[5 + j] >= 0x80) {
                        break;
                    }
                    if (d == keys[at]) {
                        at++;
                    } else {
                        off = d != '1';
                    }
                }
                if (off) {
                    continue;
                }
            }
            if (!it_block(&s_it, bl)) {
                break;
            }
            for (int k = 0; k < 64 && s_it.p < s_it.end && it_next(&s_it); k++) {
                int f = keys_fit(s_it.key, s_it.klen, keys, n, &cut);
                if (n == 1 && f == 0 && s_it.wlen == 1 && s_it.word[0] <= 'Z' &&
                    s_it.word[0] != 'I') {
                    continue; /* "W", the letter: not what one key means */
                }
                if (f == 0 && c) {
                    cand_add(c, key_score((const char *)s_it.word, s_it.wlen, s_it.rank) + l->bonus,
                             s_it.word, s_it.wlen);
                } else if (f > 0 && b) {
                    consider(b, s_it.rank + l->bonus, s_it.word, s_it.wlen);
                }
            }
        }
    }
    for (int i = 0; i < s_nmine; i++) {
        const mine_t *m = &s_mine[i];
        int f = m->count >= 2 ? keys_fit(m->k, m->kn, keys, n, &cut) : -1;
        int wn = (int)strlen(m->w);
        if (f == 0 && c) {
            cand_add(c, key_score(m->w, wn, RANK_MINE + 60), (const uint8_t *)m->w, wn);
        } else if (f > 0 && b) {
            consider(b, RANK_MINE, (const uint8_t *)m->w, wn);
        }
    }
}

/* Whether a is b with other capitals. */
static bool case_same(const char *a, const char *b)
{
    while (*a && *b) {
        int la, lb;
        if (utf8_lower(utf8_decode(a, -1, &la)) != utf8_lower(utf8_decode(b, -1, &lb))) {
            return false;
        }
        a += la > 0 ? la : 1;
        b += lb > 0 ? lb : 1;
    }
    return *a == *b;
}

int words_by_keys(const char *keys, int n, char out[][WORDS_MAX], int max, bool *part)
{
    ensure();
    int score[KEYS_MAX];
    cands_t c = {out, score, 0, max > KEYS_MAX ? KEYS_MAX : max};
    *part = false;
    if (n <= 0 || n >= WORDS_MAX / 2 || max <= 0) {
        return 0;
    }
    keys_scan(keys, n, &c, NULL);
    for (int i = 1; i < c.n; i++) { /* "Good" after "good": # makes that */
        for (int j = 0; j < i; j++) {
            if (case_same(out[i], out[j])) {
                memmove(out[i], out[i + 1], (size_t)(c.n - i - 1) * WORDS_MAX);
                c.n--;
                i--;
                break;
            }
        }
    }
    if (c.n) {
        return c.n;
    }
    /* the beginning of a longer one: a common word first */
    best_t b = {0};
    int cut;
    uint8_t k[KEY_MAX + 1];
    for (const char *p = s_common; *p && !b.wn && s_nlists;) {
        const char *e = strchr(p, ' ');
        int wn = e ? (int)(e - p) : 0;
        if (wn > n && wn < WORDS_MAX && keys_fit(k, fold_key(p, wn, k), keys, n, &cut) > 0) {
            consider(&b, 1, (const uint8_t *)p, wn);
        }
        p = e ? e + 1 : "";
    }
    if (!b.wn) {
        keys_scan(keys, n, NULL, &b);
    }
    if (!b.wn) {
        return 0;
    }
    keys_fit(k, fold_key(b.w, b.wn, k), keys, n, &cut);
    int at = 0;
    for (int j = 0; at < b.wn && j < cut;) { /* as many folded letters of it as were pressed */
        int len;
        uint32_t f[2];
        j += ui_char_fold(utf8_decode(b.w + at, b.wn - at, &len), f);
        at += len > 0 ? len : 1;
    }
    memcpy(out[0], b.w, (size_t)at);
    out[0][at] = '\0';
    *part = true;
    return 1;
}

void words_picked(const char *w)
{
    ensure();
    if (!s_picked || !(words_settings() & WORDS_LEARN) || !*w || strlen(w) >= WORDS_MAX) {
        return;
    }
    int i = 0;
    while (i < s_npicked && strcmp(s_picked[i], w)) {
        i++;
    }
    if (i == s_npicked - 1 && s_npicked) {
        return; /* the last one again */
    }
    if (i == s_npicked && s_npicked == WORDS_PICKS) {
        i = 0; /* the oldest goes */
    }
    if (i < s_npicked) {
        memmove(s_picked[i], s_picked[i + 1], (size_t)(s_npicked - i - 1) * WORDS_MAX);
        s_npicked--;
    }
    snprintf(s_picked[s_npicked++], WORDS_MAX, "%s", w);
    fs_mkdirs(WORDS_PATH_DIR);
    fs_writer_t f;
    if (fs_writer_open(&f, WORDS_PICKED) != 0) {
        return;
    }
    for (int j = 0; j < s_npicked; j++) {
        fs_writer_printf(&f, "%s\n", s_picked[j]);
    }
    fs_writer_commit(&f);
}
