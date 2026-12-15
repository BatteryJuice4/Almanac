#include "os/kanji.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/fs.h"
#include "hal/hal.h"
#include "ui/utf8.h"

#define TAG "kanji"

#define DICT       "/sd/PDA/words/ja.kanji"
#define MINE       "/sd/PDA/words/kanji.txt"
#define BLOCK      4096
#define CACHE      24     /* blocks kept */
#define CLASSES    512
#define BLOCKS_MAX 8192
#define READING    20     /* kana of one word, at most */
#define NODES      3000
#define PER_WORD   48     /* ways to write one reading looked at */
#define STEPS      900    /* paths looked at for kanji_options */
#define MINE_MAX   400
#define UNKNOWN    10000  /* a kana no word explains */
#define LEARNED    4000   /* how much likelier a word chosen before gets */
#define NONE       0xFFFF

typedef struct {
    int32_t f;      /* the cheapest way from the start to the end of this word */
    uint16_t cost, l, r, prev;
    uint16_t next;  /* of the words ending at the same place */
    uint8_t s, e;   /* kana */
    uint8_t kind;   /* 0: the kana, 1: katakana, else bytes of the text */
    uint16_t text;  /* in z->pool */
} node_t;

typedef struct {
    int32_t g; /* the way from here to the end */
    uint16_t node, up;
    bool done;
} step_t;

typedef struct {
    char kana[READING * 3 + 1];
    char text[61];
} mine_t;

typedef struct {
    uint8_t conn[CLASSES * CLASSES];
    uint8_t index[48 * 1024];
    uint32_t at[BLOCKS_MAX]; /* each block's first reading in index */
    uint8_t cache[CACHE][BLOCK];
    int32_t cached[CACHE];
    uint32_t used[CACHE], clock;
    node_t node[NODES];
    int nn;
    uint16_t ends[KANJI_READ + 1]; /* words ending there */
    char pool[40 * 1024];
    int npool;
    step_t step[STEPS];
    mine_t mine[MINE_MAX];
    int nmine;
    int32_t lcost[CLASSES];
    uint16_t lprev[CLASSES], lseen[CLASSES], stamp;
    kanji_work_t work;
} area_t;

static area_t *z;
static int s_fd = -1;      /* open only while something is looked up: the card may go */
static uint8_t s_head[64]; /* of the dictionary whose index is in z (all 0: none) */
static uint32_t s_mine_size, s_mine_time;
static struct {
    uint32_t blocks, off_blocks;
    uint16_t nl, nr, nfunc, step, bos_l, bos_r, unk_l, unk_r;
} d;

static uint32_t le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static bool read_at(uint32_t off, void *buf, uint32_t len)
{
    return hal_fs_seek(s_fd, off) >= 0 && hal_fs_read(s_fd, buf, (int)len) == (int)len;
}

/* ---- The user's choices ---- */

static void mine_add(const char *kana, const char *text)
{
    int i = 0;
    while (i < z->nmine && strcmp(z->mine[i].kana, kana)) {
        i++;
    }
    if (i == MINE_MAX) { /* full: the oldest goes */
        i = 0;
    }
    if (i < z->nmine) {
        memmove(&z->mine[i], &z->mine[i + 1], (size_t)(z->nmine - i - 1) * sizeof(mine_t));
        z->nmine--;
    }
    mine_t *m = &z->mine[z->nmine++];
    snprintf(m->kana, sizeof(m->kana), "%s", kana);
    snprintf(m->text, sizeof(m->text), "%s", text);
}

static void mine_load(void)
{
    hal_fs_entry_t e = {0};
    if (hal_fs_stat(MINE, &e) < 0) {
        e.size = e.mtime = 0;
    }
    if (e.size == s_mine_size && e.mtime == s_mine_time) {
        return;
    }
    s_mine_size = e.size;
    s_mine_time = e.mtime;
    z->nmine = 0;
    fs_reader_t r;
    if (fs_reader_open(&r, MINE) < 0) {
        return;
    }
    char line[160];
    while (fs_reader_line(&r, line, sizeof(line)) >= 0) {
        char *t = strchr(line, '\t');
        if (t && t > line && t - line <= READING * 3 && t[1] && strlen(t + 1) < 61) {
            *t = '\0';
            mine_add(line, t + 1);
        }
    }
    fs_reader_close(&r);
}

static void mine_save(void)
{
    fs_writer_t w;
    if (fs_writer_open(&w, MINE) < 0) {
        return;
    }
    for (int i = 0; i < z->nmine; i++) {
        fs_writer_printf(&w, "%s\t%s\n", z->mine[i].kana, z->mine[i].text);
    }
    fs_writer_commit(&w);
}

/* ---- The dictionary ---- */

static bool load(const uint8_t *h)
{
    if (memcmp(h, "ALKAN", 6) || le16(h + 6) != 1) {
        LOG_W(TAG, "%s is not a dictionary this version reads", DICT);
        return false;
    }
    d.blocks = le32(h + 8);
    uint32_t conn = le32(h + 12), index = le32(h + 16), nindex = le32(h + 20);
    d.off_blocks = le32(h + 24);
    d.nl = le16(h + 36);
    d.nr = le16(h + 38);
    d.nfunc = le16(h + 40);
    d.step = le16(h + 42);
    d.bos_l = le16(h + 44);
    d.bos_r = le16(h + 46);
    d.unk_l = le16(h + 48);
    d.unk_r = le16(h + 50);
    if (!d.blocks || d.blocks > BLOCKS_MAX || nindex > sizeof(z->index) || d.nl > CLASSES ||
        d.nr > CLASSES || d.bos_l >= d.nl || d.bos_r >= d.nr || d.unk_l >= d.nl ||
        d.unk_r >= d.nr || !read_at(conn, z->conn, (uint32_t)d.nl * d.nr) ||
        !read_at(index, z->index, nindex)) {
        LOG_W(TAG, "%s is damaged", DICT);
        return false;
    }
    uint32_t p = 0;
    for (uint32_t i = 0; i < d.blocks; i++) {
        z->at[i] = p;
        if (p >= nindex || p + 1u + z->index[p] > nindex) {
            LOG_W(TAG, "%s is damaged", DICT);
            return false;
        }
        p += 1u + z->index[p];
    }
    for (int i = 0; i < CACHE; i++) {
        z->cached[i] = -1;
        z->used[i] = 0;
    }
    z->clock = 0;
    z->stamp = 0;
    memset(z->lseen, 0, sizeof(z->lseen));
    z->nmine = 0;
    s_mine_size = s_mine_time = 0;
    return true;
}

static void dict_close(void)
{
    if (s_fd >= 0) {
        hal_fs_close(s_fd);
        s_fd = -1;
    }
}

/* Opens the dictionary; its index is read only when the card has another one than before. */
static bool dict_open(void)
{
    uint8_t h[64];
    size_t size;
    z = hal_kanji_area(&size);
    if (!z || size < sizeof(*z) || (s_fd = hal_fs_open(DICT, HAL_FS_READ)) < 0) {
        return false;
    }
    bool ok = read_at(0, h, sizeof(h));
    if (ok && memcmp(h, s_head, sizeof(h))) {
        memset(s_head, 0, sizeof(s_head));
        ok = load(h);
        if (ok) {
            memcpy(s_head, h, sizeof(h));
        }
    }
    if (ok) {
        mine_load();
    } else {
        dict_close();
    }
    return ok;
}

kanji_work_t *kanji_work(void)
{
    size_t size;
    area_t *a = hal_kanji_area(&size);
    return a && size >= sizeof(*a) ? &a->work : NULL;
}

bool kanji_ready(void)
{
    bool ok = dict_open();
    dict_close();
    return ok;
}

static const uint8_t *block(uint32_t b)
{
    int old = 0;
    for (int i = 0; i < CACHE; i++) {
        if (z->cached[i] == (int32_t)b) {
            z->used[i] = ++z->clock;
            return z->cache[i];
        }
        old = z->used[i] < z->used[old] ? i : old;
    }
    z->cached[old] = -1;
    if (!read_at(d.off_blocks + b * BLOCK, z->cache[old], BLOCK)) {
        LOG_W(TAG, "cannot read the dictionary");
        return NULL;
    }
    z->cached[old] = (int32_t)b;
    z->used[old] = ++z->clock;
    return z->cache[old];
}

static int key_cmp(const uint8_t *a, int na, const uint8_t *b, int nb)
{
    int c = memcmp(a, b, (size_t)(na < nb ? na : nb));
    return c ? c : na - nb;
}

/* The block a reading would be in. */
static uint32_t block_of(const uint8_t *k, int n)
{
    uint32_t lo = 0, hi = d.blocks;
    while (hi - lo > 1) {
        uint32_t m = (lo + hi) / 2;
        const uint8_t *q = z->index + z->at[m];
        if (key_cmp(q + 1, q[0], k, n) <= 0) {
            lo = m;
        } else {
            hi = m;
        }
    }
    return lo;
}

/* ---- The words in the kana ---- */

static uint8_t s_key[KANJI_READ];              /* as the dictionary writes them */
static uint8_t s_byte[KANJI_READ + 1];         /* where each begins in the text */
static const char *s_kana;
static int s_n;

/* Reads the text into s_key; false if it is not all kana or is too long. */
static bool read_kana(const char *kana, int n)
{
    s_kana = kana;
    s_n = 0;
    for (int i = 0; i < n;) {
        int l;
        uint32_t cp = utf8_decode(kana + i, n - i, &l);
        cp = cp >= 0x30A1 && cp <= 0x30F6 ? cp - 0x60 : cp;
        if (s_n >= KANJI_READ || !((cp >= 0x3041 && cp <= 0x3096) || cp == 0x30FC)) {
            return false;
        }
        s_byte[s_n] = (uint8_t)i;
        s_key[s_n++] = cp == 0x30FC ? 0x57 : (uint8_t)(cp - 0x3040);
        i += l;
    }
    s_byte[s_n] = (uint8_t)n;
    return s_n > 0;
}

/* Kana [s, e) as hiragana or katakana into out. */
static int put_kana(int s, int e, bool katakana, char *out)
{
    int n = 0;
    for (; s < e; s++) {
        uint32_t cp = s_key[s] == 0x57 ? 0x30FC : s_key[s] + (katakana ? 0x30A0u : 0x3040u);
        n += utf8_encode(cp, out + n);
    }
    out[n] = '\0';
    return n;
}

static int node_text(const node_t *q, char *out)
{
    if (q->kind < 2) {
        return put_kana(q->s, q->e, q->kind == 1, out);
    }
    memcpy(out, z->pool + q->text, q->kind);
    out[q->kind] = '\0';
    return q->kind;
}

static int32_t conn(uint16_t r, uint16_t l)
{
    return (int32_t)z->conn[(uint32_t)r * d.nl + l] * d.step;
}

/* Puts a word into the net, joined to the likeliest one before it. */
static void add_node(int s, int e, uint16_t l, uint16_t r, int32_t cost, uint8_t kind,
                     const uint8_t *text)
{
    if (z->nn >= NODES || l >= d.nl || r >= d.nr ||
        (kind > 1 && z->npool + kind > (int)sizeof(z->pool))) {
        return;
    }
    if (z->lseen[l] != z->stamp) { /* worked out once for each kind of word starting here */
        int32_t best = INT32_MAX;
        uint16_t from = NONE;
        if (s == 0) {
            best = conn(d.bos_r, l);
        }
        for (uint16_t i = s ? z->ends[s] : NONE; i != NONE; i = z->node[i].next) {
            int32_t c = z->node[i].f + conn(z->node[i].r, l);
            if (c < best) {
                best = c;
                from = i;
            }
        }
        z->lseen[l] = z->stamp;
        z->lcost[l] = best;
        z->lprev[l] = from;
    }
    node_t *q = &z->node[z->nn];
    q->cost = (uint16_t)(cost < 0 ? 0 : cost);
    q->f = z->lcost[l] + q->cost;
    q->l = l;
    q->r = r;
    q->prev = z->lprev[l];
    q->s = (uint8_t)s;
    q->e = (uint8_t)e;
    q->kind = kind;
    if (kind > 1) {
        q->text = (uint16_t)z->npool;
        memcpy(z->pool + z->npool, text, kind);
        z->npool += kind;
    }
    q->next = z->ends[e];
    z->ends[e] = (uint16_t)z->nn++;
}

/* The words of one reading (p: its count and entries), kana [s, e). */
static void add_words(const uint8_t *p, const uint8_t *end, int s, int e)
{
    char kana[READING * 3 + 1];
    int nk = put_kana(s, e, false, kana);
    const char *mine = NULL;
    for (int i = 0; i < z->nmine && !mine; i++) {
        mine = strcmp(z->mine[i].kana, kana) ? NULL : z->mine[i].text;
    }
    int count = *p++;
    for (int i = 0; i < count && p + 5 <= end; i++) {
        uint32_t v = le32(p);
        uint8_t len = p[4];
        p += 5;
        if (len > 60 || (len > 1 && p + len > end)) {
            return;
        }
        bool chosen = false;
        if (mine) {
            char t[READING * 3 + 1];
            const char *as = len > 1 ? (const char *)p : t;
            int n = len > 1 ? len : len ? put_kana(s, e, true, t) : (memcpy(t, kana, sizeof(t)), nk);
            chosen = (int)strlen(mine) == n && !memcmp(mine, as, (size_t)n);
        }
        if (i < PER_WORD || chosen) {
            add_node(s, e, v & 511, v >> 9 & 511, (int32_t)(v >> 18) - (chosen ? LEARNED : 0), len, p);
        }
        p += len > 1 ? len : 0;
    }
}

/* Every word of the dictionary that begins at kana s. */
static void words_at(int s)
{
    const uint8_t *k = s_key + s;
    int max = s_n - s > READING ? READING : s_n - s;
    int64_t last = -1;
    for (int n = 1; n <= max; n++) {
        uint32_t b = block_of(k, n);
        if ((int64_t)b == last) {
            continue; /* read for the shorter ones */
        }
        last = b;
        const uint8_t *p = block(b), *end = p ? p + BLOCK : NULL;
        if (!p) {
            return;
        }
        uint8_t key[256];
        while (p + 2 < end && p[0] != 0xFF) {
            int sh = p[0], rest = p[1];
            if (sh + rest > READING || p + 3 + rest > end) {
                break;
            }
            memcpy(key + sh, p + 2, (size_t)rest);
            int nk = sh + rest;
            p += 2 + rest;
            int same = 0;
            while (same < nk && same < max && key[same] == k[same]) {
                same++;
            }
            if (same == nk && nk >= n) {
                add_words(p, end, s, s + nk);
            } else if (same < nk && (same >= max || key[same] > k[same])) {
                return; /* past every beginning of k */
            }
            int count = *p++;
            for (int i = 0; i < count && p + 5 <= end; i++) {
                p += 5 + (p[4] > 1 ? p[4] : 0);
            }
        }
    }
}

/* The net of words over the kana; the best last one, or NONE. */
static uint16_t build(const char *kana, int n)
{
    if (!read_kana(kana, n) || !dict_open()) {
        return NONE;
    }
    z->nn = z->npool = 0;
    memset(z->ends, 0xFF, sizeof(z->ends));
    for (int s = 0; s < s_n; s++) {
        if (s && z->ends[s] == NONE) {
            continue;
        }
        if (++z->stamp == 0) {
            memset(z->lseen, 0, sizeof(z->lseen));
            z->stamp = 1;
        }
        add_node(s, s + 1, d.unk_l, d.unk_r, UNKNOWN, 0, NULL); /* there is always a way */
        words_at(s);
    }
    dict_close();
    uint16_t best = NONE;
    int32_t cost = INT32_MAX;
    for (uint16_t i = z->ends[s_n]; i != NONE; i = z->node[i].next) {
        int32_t c = z->node[i].f + conn(z->node[i].r, d.bos_l);
        if (c < cost) {
            cost = c;
            best = i;
        }
    }
    return best;
}

int kanji_convert(const char *kana, int n, kanji_seg_t *segs, int max)
{
    uint16_t at = build(kana, n);
    uint16_t path[KANJI_READ];
    int np = 0;
    for (; at != NONE && np < KANJI_READ; at = z->node[at].prev) {
        path[np++] = at;
    }
    int count = 0;
    while (np--) {
        const node_t *q = &z->node[path[np]];
        char t[64];
        int len = node_text(q, t);
        kanji_seg_t *g = count ? &segs[count - 1] : NULL;
        /* A word that only goes with the one before it belongs to its phrase. */
        if (!g || (q->l >= d.nfunc && count < max) || strlen(g->text) + (size_t)len >= KANJI_TEXT) {
            if (count >= max) {
                return 0;
            }
            g = &segs[count++];
            g->start = s_byte[q->s];
            g->text[0] = '\0';
        }
        strcat(g->text, t);
        g->len = (uint8_t)(s_byte[q->e] - g->start);
    }
    return count;
}

/* Whether a way is made of scraps: "た|中", "は|死" for たなか, はし. */
static bool scraps(int i)
{
    int words = 0, shorts = 0, n = 0;
    bool odd = false;
    for (; i != NONE; i = z->step[i].up, n++) {
        const node_t *q = &z->node[z->step[i].node];
        bool func = q->l < d.nfunc;
        odd = odd || (n == 0 && func && z->step[i].up != NONE);
        words += !func;
        shorts += !func && q->e - q->s == 1;
    }
    return odd || (words > 1 && shorts);
}

/* Goes through the ways to write s_kana, cheapest first, until `each` says stop. */
static void ways(bool (*each)(void *, const char *text, const node_t *first), void *ctx)
{
    int n = 0;
    bool first = true;
    for (uint16_t i = z->ends[s_n]; i != NONE && n < STEPS; i = z->node[i].next) {
        z->step[n++] = (step_t){conn(z->node[i].r, d.bos_l), i, NONE, false};
    }
    for (;;) {
        int best = -1;
        int32_t cost = INT32_MAX;
        for (int i = 0; i < n; i++) {
            int32_t c = z->step[i].done ? INT32_MAX : z->step[i].g + z->node[z->step[i].node].f;
            if (c < cost) {
                cost = c;
                best = i;
            }
        }
        if (best < 0) {
            return;
        }
        z->step[best].done = true;
        const node_t *q = &z->node[z->step[best].node];
        if (q->s == 0) {
            char text[KANJI_TEXT];
            int len = 0;
            for (int i = best; i != NONE && len + 64 < KANJI_TEXT; i = z->step[i].up) {
                len += node_text(&z->node[z->step[i].node], text + len);
            }
            if ((first || !scraps(best)) && !each(ctx, text, q)) {
                return;
            }
            first = false;
            continue;
        }
        for (uint16_t i = z->ends[q->s]; i != NONE && n < STEPS; i = z->node[i].next) {
            z->step[n++] = (step_t){z->step[best].g + q->cost + conn(z->node[i].r, q->l), i,
                                    (uint16_t)best, false};
        }
    }
}

typedef struct {
    char (*out)[KANJI_TEXT];
    int n, max;
} opts_t;

static bool add_option(void *ctx, const char *text, const node_t *first)
{
    (void)first;
    opts_t *o = ctx;
    for (int i = 0; i < o->n; i++) {
        if (!strcmp(o->out[i], text)) {
            return true;
        }
    }
    if (o->n < o->max) {
        snprintf(o->out[o->n++], KANJI_TEXT, "%s", text);
    }
    return o->n < o->max;
}

int kanji_options(const char *kana, int n, char out[][KANJI_TEXT], int max)
{
    if (max < 3 || build(kana, n) == NONE) {
        return 0;
    }
    opts_t o = {out, 0, max - 2};
    ways(add_option, &o);
    o.max = max;
    char t[KANJI_TEXT];
    for (int i = 0; i < 2; i++) {
        put_kana(0, s_n, i == 1, t);
        add_option(&o, t, NULL);
    }
    return o.n;
}

typedef struct {
    const char *want;
    bool found;
    char kana[READING * 3 + 1], text[64];
} learn_t;

static bool find_way(void *ctx, const char *text, const node_t *first)
{
    learn_t *l = ctx;
    if (!strcmp(text, l->want)) {
        l->found = true;
        put_kana(first->s, first->e, false, l->kana);
        node_text(first, l->text);
    }
    return !l->found;
}

void kanji_learn(const char *kana, int n, const char *text)
{
    learn_t l = {.want = text};
    if (build(kana, n) == NONE) {
        return;
    }
    ways(find_way, &l);
    if (l.found && strlen(l.text) <= 60) {
        mine_add(l.kana, l.text);
        mine_save();
    }
}

/* ---- Suggestions while typing ---- */

#define PREDICT_BLOCKS 3 /* read at most, for one suggestion */
#define PREDICT_MORE   4 /* kana a suggestion adds, at most */
#define PREDICT_KANA   500 /* how much less likely each of them makes it */
#define PREDICT_COST   6500 /* rarer words are not suggested (half of Mozc's cost more than 7,370) */

int kanji_predict(const char *kana, int n, char *out, int cap, char *reading, int rcap, bool *word)
{
    *word = false;
    if (!read_kana(kana, n) || s_n < 2 || !dict_open()) {
        dict_close();
        return 0;
    }
    const uint8_t *k = s_key;
    int best_cost = 0x7FFFFFFF, best_n = 0, found = 0;
    uint8_t key[256];
    for (uint32_t b = block_of(k, s_n), last = b + PREDICT_BLOCKS; b < d.blocks && b < last; b++) {
        const uint8_t *p = block(b), *end = p ? p + BLOCK : NULL;
        if (!p) {
            break;
        }
        while (p + 2 < end && p[0] != 0xFF) {
            int sh = p[0], rest = p[1];
            if (sh + rest > READING || p + 3 + rest > end) {
                break;
            }
            memcpy(key + sh, p + 2, (size_t)rest);
            int nk = sh + rest;
            p += 2 + rest;
            int c = memcmp(key, k, (size_t)(nk < s_n ? nk : s_n));
            if (c > 0) {
                goto done; /* past every reading beginning with the kana */
            }
            bool fits = c == 0 && nk >= s_n && nk <= s_n + PREDICT_MORE;
            *word = *word || (c == 0 && nk == s_n);
            int count = *p++;
            for (int i = 0; i < count && p + 5 <= end; i++) {
                uint32_t v = le32(p);
                uint8_t len = p[4];
                p += 5;
                if (len > 1 && (len > 60 || p + len > end)) {
                    goto done;
                }
                if (fits && (int32_t)(v >> 18) <= PREDICT_COST) {
                    char kn[READING * 3 + 1], t[64];
                    int kl = 0;
                    for (int j = 0; j < nk; j++) {
                        kl += utf8_encode(key[j] == 0x57 ? 0x30FC : key[j] + 0x3040u, kn + kl);
                    }
                    kn[kl] = '\0';
                    int tl = len > 1 ? len : kl;
                    memcpy(t, len > 1 ? (const char *)p : kn, (size_t)tl);
                    t[tl] = '\0';
                    if (len == 1) { /* in katakana */
                        tl = 0;
                        for (int j = 0; j < nk; j++) {
                            tl += utf8_encode(key[j] == 0x57 ? 0x30FC : key[j] + 0x30A0u, t + tl);
                        }
                        t[tl] = '\0';
                    }
                    if (nk == s_n && (len <= 1 || !strcmp(t, kn))) {
                        p += len > 1 ? len : 0;
                        continue; /* the kana as typed, or in katakana: nothing to offer */
                    }
                    int32_t cost = (int32_t)(v >> 18) + (nk - s_n) * PREDICT_KANA; /* shorter, likelier */
                    for (int m = 0; m < z->nmine; m++) {
                        if (!strcmp(z->mine[m].kana, kn) && !strcmp(z->mine[m].text, t)) {
                            cost -= LEARNED;
                        }
                    }
                    if (cost < best_cost && tl < cap && kl < rcap) {
                        best_cost = cost;
                        best_n = tl;
                        memcpy(out, t, (size_t)tl + 1);
                        memcpy(reading, kn, (size_t)kl + 1);
                        found = 1;
                    }
                }
                p += len > 1 ? len : 0;
            }
        }
    }
done:
    dict_close();
    return found ? best_n : 0;
}
