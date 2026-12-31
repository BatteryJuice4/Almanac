/*
 * jmorph.c — Japanese words with a MeCab dictionary read from the card (jmorph.h).
 *
 * What MeCab does (its tokenizer.cpp, viterbi.cpp, darts.h and char_property.h, which we follow
 * step for step, ties included, so the words come out the same), here with every read of the
 * dictionary going through a page cache:
 *   - at each character where a word ended, the words of the dictionary that start there (a
 *     common-prefix search of its double array), and words made up for unknown text by the
 *     character's kind (char.bin's categories, unk.dic's entries);
 *   - each new word joins the cheapest word ending where it starts: that word's cost, the
 *     connection cost between the two (matrix.bin) and the new word's own;
 *   - after the last character, the cheapest path back from the end is the sentence's words.
 * Untested on hardware: how long the card's reads take decides the speed (jm_stats).
 */
#include "os/jmorph.h"

#include <string.h>

#include "hal.h"

#define NODES       4000  /* words in a sentence's lattice */
#define OUT_MAX     12288 /* the words' "surface,features" text */
#define RESULTS     64    /* dictionary words starting at one place */
#define CATS        32    /* character categories */
#define WAYS        4     /* the cache: sets of WAYS pages */
#define NONE        0xFFFFu
#define MAX_GROUP   24 /* MeCab's DEFAULT_MAX_GROUPING_SIZE */
#define FEATURE_MAX 512

enum { P_SYS, P_UNK, P_MATRIX, P_CHAR, PARTS };

typedef struct {
    uint32_t da, tok, feat; /* each section's place in the file */
} dic_t;

typedef struct {
    uint16_t pos, len, rlen; /* surface: its start and length; rlen: with the spaces before it */
    uint16_t lc, rc;
    int16_t wcost;
    uint8_t unk;      /* the feature is unk.dic's */
    uint32_t feature; /* its place in its dictionary's features */
    int32_t cost;
    uint16_t prev, bnext, enext;
} node_t;

typedef struct {
    uint32_t type, def, length, group, invoke;
} cinfo_t;

struct jm {
    int fd;
    uint32_t part_at[PARTS], part_size[PARTS];
    dic_t sys, unk;
    uint16_t lsize, rsize;
    uint32_t csize;
    struct {
        uint32_t tok;
        uint16_t n;
    } unk_tok[CATS];
    uint32_t space; /* the space character's category bits (MeCab's space_) */
    /* the cache: npages pages after the struct (jm_open_cache) */
    uint32_t npages, sets;
    uint32_t *tag; /* page number + 1, 0: empty */
    uint32_t *age, clock;
    uint32_t reads, hits;
    uint8_t (*page)[JM_PAGE];
    /* the sentence */
    char text[JM_TEXT_MAX + 8];
    int len, pos;
    bool done;
    node_t node[NODES];
    int nnodes;
    uint16_t begin_list[JM_TEXT_MAX + 1], end_list[JM_TEXT_MAX + 1];
    /* the words */
    int nwords;
    uint16_t word_at[NODES / 4];
    char out[OUT_MAX];
};

#define JM_ALIGN8(n) (((n) + 7u) & ~(size_t)7u)

size_t jm_need_cache(uint32_t pages)
{
    pages = pages < WAYS ? WAYS : pages - pages % WAYS;
    return JM_ALIGN8(sizeof(jm_t)) + JM_ALIGN8(8u * pages) + (size_t)pages * JM_PAGE;
}

size_t jm_need(void)
{
    return jm_need_cache(JM_PAGES);
}

uint32_t jm_pages_for(size_t size)
{
    size_t fixed = JM_ALIGN8(sizeof(jm_t));
    uint32_t pages = size > fixed ? (uint32_t)((size - fixed) / (JM_PAGE + 8u)) : 0;
    pages -= pages % WAYS;
    while (pages >= WAYS && jm_need_cache(pages) > size) {
        pages -= WAYS;
    }
    return pages;
}

/* ---- The cache ------------------------------------------------------------------------- */

/* Copies n bytes at the file's offset `at` into out; false on a read error. */
static bool get(jm_t *m, uint32_t at, void *out, uint32_t n)
{
    uint8_t *o = out;
    while (n) {
        uint32_t pg = at / JM_PAGE, off = at % JM_PAGE;
        uint32_t take = JM_PAGE - off < n ? JM_PAGE - off : n;
        int set = (int)(pg % m->sets), slot = -1, oldest = set * WAYS;
        for (int w = set * WAYS; w < set * WAYS + WAYS; w++) {
            if (m->tag[w] == pg + 1) {
                slot = w;
                break;
            }
            if (m->tag[w] == 0 || m->age[w] < m->age[oldest]) {
                oldest = w;
                if (m->tag[w] == 0) {
                    break;
                }
            }
        }
        if (slot >= 0) {
            m->hits++;
        } else {
            slot = oldest;
            m->tag[slot] = 0;
            if (hal_fs_seek(m->fd, pg * JM_PAGE) < 0 ||
                hal_fs_read(m->fd, m->page[slot], JM_PAGE) < 0) {
                return false;
            }
            m->tag[slot] = pg + 1;
            m->reads++;
        }
        m->age[slot] = ++m->clock;
        memcpy(o, m->page[slot] + off, take);
        o += take;
        at += take;
        n -= take;
    }
    return true;
}

static uint32_t u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* A double array unit: base (signed) and check. */
static bool unit(jm_t *m, const dic_t *d, uint32_t i, int32_t *base, uint32_t *check)
{
    uint8_t b[8];
    if (!get(m, d->da + i * 8u, b, 8)) {
        return false;
    }
    *base = (int32_t)u32(b);
    *check = u32(b + 4);
    return true;
}

/* ---- MeCab's pieces --------------------------------------------------------------------- */

/* darts.h's commonPrefixSearch: the values and lengths of the keys that start key[0..len). */
static int prefix_search(jm_t *m, const dic_t *d, const char *key, int len, int32_t *val, int *klen,
                         int cap, bool *io)
{
    int32_t b, n;
    uint32_t chk;
    int num = 0;
    if (!unit(m, d, 0, &b, &chk)) {
        goto fail;
    }
    for (int i = 0; i < len; i++) {
        uint32_t p = (uint32_t)b;
        if (!unit(m, d, p, &n, &chk)) {
            goto fail;
        }
        if ((uint32_t)b == chk && n < 0) {
            if (num < cap) {
                val[num] = -n - 1;
                klen[num] = i;
            }
            num++;
        }
        p = (uint32_t)b + (uint8_t)key[i] + 1u;
        int32_t nb;
        if (!unit(m, d, p, &nb, &chk)) {
            goto fail;
        }
        if ((uint32_t)b == chk) {
            b = nb;
        } else {
            return num < cap ? num : cap;
        }
    }
    {
        uint32_t p = (uint32_t)b;
        if (!unit(m, d, p, &n, &chk)) {
            goto fail;
        }
        if ((uint32_t)b == chk && n < 0) {
            if (num < cap) {
                val[num] = -n - 1;
                klen[num] = len;
            }
            num++;
        }
    }
    return num < cap ? num : cap;
fail:
    *io = true;
    return 0;
}

/* darts.h's exactMatchSearch: the key's value, or -1. */
static int32_t exact_search(jm_t *m, const dic_t *d, const char *key, int len)
{
    int32_t b, n;
    uint32_t chk;
    if (!unit(m, d, 0, &b, &chk)) {
        return -1;
    }
    for (int i = 0; i < len; i++) {
        uint32_t p = (uint32_t)b + (uint8_t)key[i] + 1u;
        if (!unit(m, d, p, &n, &chk)) {
            return -1;
        }
        if ((uint32_t)b == chk) {
            b = n;
        } else {
            return -1;
        }
    }
    if (!unit(m, d, (uint32_t)b, &n, &chk)) {
        return -1;
    }
    return (uint32_t)b == chk && n < 0 ? -n - 1 : -1;
}

/* ucs.h's utf8_to_ucs2 (beyond the BMP: 0, as MeCab). */
static uint16_t ucs2(const char *b, const char *end, int *mblen)
{
    const unsigned char *u = (const unsigned char *)b;
    long len = end - b;
    if (u[0] < 0x80) {
        *mblen = 1;
        return u[0];
    }
    if (len >= 2 && (u[0] & 0xe0) == 0xc0) {
        *mblen = 2;
        return (uint16_t)(((u[0] & 0x1f) << 6) | (u[1] & 0x3f));
    }
    if (len >= 3 && (u[0] & 0xf0) == 0xe0) {
        *mblen = 3;
        return (uint16_t)(((u[0] & 0x0f) << 12) | ((u[1] & 0x3f) << 6) | (u[2] & 0x3f));
    }
    if (len >= 4 && (u[0] & 0xf8) == 0xf0) {
        *mblen = 4;
    } else if (len >= 5 && (u[0] & 0xfc) == 0xf8) {
        *mblen = 5;
    } else if (len >= 6 && (u[0] & 0xfe) == 0xfc) {
        *mblen = 6;
    } else {
        *mblen = 1;
    }
    return 0;
}

/* char_property.h's getCharInfo: a CharInfo as its bit fields (type 18, default_type 8,
 * length 4, group 1, invoke 1, from the lowest bit). */
static cinfo_t char_info(jm_t *m, const char *b, const char *end, int *mblen, bool *io)
{
    uint16_t t = ucs2(b, end, mblen);
    cinfo_t c = {0};
    uint8_t v[4];
    if (t == 0xFFFF) { /* past MeCab's table (it reads beyond it): nothing known */
        return c;
    }
    if (!get(m, m->part_at[P_CHAR] + 4u + 32u * m->csize + 4u * t, v, 4)) {
        *io = true;
        return c;
    }
    uint32_t w = u32(v);
    c.type = w & 0x3FFFF;
    c.def = (w >> 18) & 0xFF;
    c.length = (w >> 26) & 0xF;
    c.group = (w >> 30) & 1;
    c.invoke = (w >> 31) & 1;
    return c;
}

/* char_property.h's seekToOtherType. */
static const char *seek_other(jm_t *m, const char *b, const char *end, uint32_t ctype,
                              cinfo_t *fail, int *mblen, int *clen, bool *io)
{
    const char *p = b;
    *clen = 0;
    while (p != end) {
        *fail = char_info(m, p, end, mblen, io);
        if (!(ctype & fail->type)) {
            break;
        }
        p += *mblen;
        (*clen)++;
        ctype = fail->type;
    }
    return p;
}

static int new_node(jm_t *m)
{
    if (m->nnodes >= NODES) {
        return -1;
    }
    node_t *n = &m->node[m->nnodes];
    memset(n, 0, sizeof(*n));
    n->prev = n->bnext = n->enext = NONE;
    return m->nnodes++;
}

/* A token of dictionary d (index i) into node n (read_node_info). */
static bool read_token(jm_t *m, const dic_t *d, uint32_t i, node_t *n)
{
    uint8_t t[16];
    if (!get(m, d->tok + i * 16u, t, 16)) {
        return false;
    }
    n->lc = (uint16_t)(t[0] | t[1] << 8);
    n->rc = (uint16_t)(t[2] | t[3] << 8);
    n->wcost = (int16_t)(t[6] | t[7] << 8);
    n->feature = u32(t + 8);
    n->unk = d == &m->unk;
    return true;
}

/* tokenizer.cpp's ADDUNKNWON: the category's unknown words over [b2, b3). */
static int add_unknown(jm_t *m, const cinfo_t *ci, const char *b1, const char *b2, const char *b3,
                       int head, bool *io, bool *full)
{
    uint32_t def = ci->def < CATS ? ci->def : 0;
    for (uint32_t k = 0; k < m->unk_tok[def].n; k++) {
        int i = new_node(m);
        if (i < 0) {
            *full = true;
            return head;
        }
        node_t *n = &m->node[i];
        if (!read_token(m, &m->unk, m->unk_tok[def].tok + k, n)) {
            *io = true;
            return head;
        }
        n->pos = (uint16_t)(b2 - m->text);
        n->len = (uint16_t)(b3 - b2);
        n->rlen = (uint16_t)(b3 - b1);
        n->bnext = (uint16_t)head;
        head = i;
    }
    return head;
}

/* tokenizer.cpp's lookup: the words starting at b (after any spaces), as a bnext list. */
static int lookup(jm_t *m, const char *b, const char *end, bool *io, bool *full)
{
    cinfo_t ci = {0}, fail;
    int mblen = 0, clen = 0, head = NONE;
    const char *b2 = seek_other(m, b, end, m->space, &ci, &mblen, &clen, io);
    int32_t val[RESULTS];
    int klen[RESULTS];
    int nr = prefix_search(m, &m->sys, b2, (int)(end - b2), val, klen, RESULTS, io);
    for (int r = 0; r < nr; r++) {
        uint32_t size = (uint32_t)val[r] & 0xFF, tok = (uint32_t)val[r] >> 8;
        for (uint32_t j = 0; j < size; j++) {
            int i = new_node(m);
            if (i < 0) {
                *full = true;
                return head;
            }
            node_t *n = &m->node[i];
            if (!read_token(m, &m->sys, tok + j, n)) {
                *io = true;
                return head;
            }
            n->len = (uint16_t)klen[r];
            n->rlen = (uint16_t)(b2 - b + klen[r]);
            n->pos = (uint16_t)(b2 - m->text);
            n->bnext = (uint16_t)head;
            head = i;
        }
    }
    if (head != NONE && !ci.invoke) {
        return head;
    }
    const char *b3 = b2 + mblen, *group_b3 = NULL;
    if (b3 > end) {
        head = add_unknown(m, &ci, b, b2, b3, head, io, full); /* as MeCab: past the end */
        if (head != NONE) {
            return head;
        }
    }
    if (ci.group) {
        const char *tmp = b3;
        b3 = seek_other(m, b3, end, ci.type, &fail, &mblen, &clen, io);
        if (clen <= MAX_GROUP) {
            head = add_unknown(m, &ci, b, b2, b3, head, io, full);
        }
        group_b3 = b3;
        b3 = tmp;
    }
    for (uint32_t i = 1; i <= ci.length; i++) {
        if (b3 > end) {
            break;
        }
        if (b3 == group_b3) {
            continue;
        }
        head = add_unknown(m, &ci, b, b2, b3, head, io, full);
        cinfo_t next = char_info(m, b3, end, &mblen, io);
        if (!(ci.type & next.type)) {
            break;
        }
        b3 += mblen;
    }
    if (head == NONE) {
        head = add_unknown(m, &ci, b, b2, b3, head, io, full);
    }
    return head;
}

/* The connection cost from a word ending (its rc) to one starting (its lc). */
static bool matrix(jm_t *m, uint16_t rc, uint16_t lc, int16_t *cost)
{
    uint8_t v[2];
    if (!get(m, m->part_at[P_MATRIX] + 4u + 2u * ((uint32_t)rc + (uint32_t)m->lsize * lc), v, 2)) {
        return false;
    }
    *cost = (int16_t)(v[0] | v[1] << 8);
    return true;
}

/* viterbi.cpp's connect: each word of the list rnode joins its cheapest left neighbour. */
static int connect(jm_t *m, int pos, int rnode)
{
    for (int r = rnode; r != NONE; r = m->node[r].bnext) {
        node_t *rn = &m->node[r];
        long best_cost = 2147483647L;
        int best = NONE;
        for (int l = m->end_list[pos]; l != NONE; l = m->node[l].enext) {
            int16_t c;
            if (!matrix(m, m->node[l].rc, rn->lc, &c)) {
                return JM_IO;
            }
            long cost = (long)m->node[l].cost + c + rn->wcost;
            if (cost < best_cost) {
                best = l;
                best_cost = cost;
            }
        }
        if (best == NONE) {
            return JM_FULL;
        }
        rn->prev = (uint16_t)best;
        rn->cost = (int32_t)best_cost;
        int x = rn->rlen + pos;
        if (x <= m->len) {
            rn->enext = m->end_list[x];
            m->end_list[x] = (uint16_t)r;
        }
    }
    return JM_OK;
}

/* ---- Open, close ---------------------------------------------------------------------- */

static bool read_dic(jm_t *m, int part, dic_t *d)
{
    uint8_t h[72];
    if (!get(m, m->part_at[part], h, sizeof(h))) {
        return false;
    }
    uint32_t magic = u32(h), dsize = u32(h + 24), tsize = u32(h + 28), fsize = u32(h + 32);
    if ((magic ^ 0xef718f77u) != m->part_size[part] || u32(h + 4) != 102) {
        return false;
    }
    if (part == P_SYS) {
        m->lsize = (uint16_t)u32(h + 16);
        m->rsize = (uint16_t)u32(h + 20);
    }
    d->da = m->part_at[part] + 72u;
    d->tok = d->da + dsize;
    d->feat = d->tok + tsize;
    return d->feat + fsize <= m->part_at[part] + m->part_size[part];
}

int jm_open(jm_t **out, void *mem, const char *path)
{
    return jm_open_cache(out, mem, JM_PAGES, path);
}

int jm_open_cache(jm_t **out, void *mem, uint32_t pages, const char *path)
{
    jm_t *m = mem;
    pages = pages < WAYS ? WAYS : pages - pages % WAYS;
    memset(m, 0, sizeof(*m));
    m->npages = pages;
    m->sets = pages / WAYS;
    m->tag = (uint32_t *)(void *)((uint8_t *)mem + JM_ALIGN8(sizeof(jm_t)));
    m->age = m->tag + pages;
    m->page = (uint8_t (*)[JM_PAGE])(void *)((uint8_t *)m->tag + JM_ALIGN8(8u * pages));
    memset(m->tag, 0, 8u * pages);
    m->fd = hal_fs_open(path, HAL_FS_READ);
    if (m->fd < 0) {
        return JM_NO_FILE;
    }
    uint8_t h[16 + 16 * PARTS];
    static const char k_names[PARTS][8] = {"sys", "unk", "matrix", "char"};
    if (hal_fs_read(m->fd, h, sizeof(h)) != (int)sizeof(h) || memcmp(h, "AJDC", 4) ||
        u32(h + 4) != 1 || u32(h + 8) != PARTS) {
        goto bad;
    }
    for (int i = 0; i < PARTS; i++) {
        const uint8_t *e = h + 16 + 16 * i;
        if (memcmp(e, k_names[i], strlen(k_names[i]) + 1)) {
            goto bad;
        }
        m->part_at[i] = u32(e + 8);
        m->part_size[i] = u32(e + 12);
    }
    if (!read_dic(m, P_SYS, &m->sys) || !read_dic(m, P_UNK, &m->unk)) {
        goto bad;
    }
    uint8_t v[4];
    if (!get(m, m->part_at[P_MATRIX], v, 4) || (uint16_t)(v[0] | v[1] << 8) != m->lsize ||
        !get(m, m->part_at[P_CHAR], v, 4)) {
        goto bad;
    }
    m->csize = u32(v);
    if (m->csize > CATS || m->part_size[P_CHAR] != 4u + 32u * m->csize + 4u * 0xFFFFu) {
        goto bad;
    }
    /* each category's unknown words (tokenizer.cpp's open) */
    for (uint32_t i = 0; i < m->csize; i++) {
        char name[33] = {0};
        if (!get(m, m->part_at[P_CHAR] + 4u + 32u * i, name, 32)) {
            goto bad;
        }
        int32_t val = exact_search(m, &m->unk, name, (int)strlen(name));
        if (val < 0) {
            goto bad;
        }
        m->unk_tok[i].tok = (uint32_t)val >> 8;
        m->unk_tok[i].n = (uint16_t)(val & 0xFF);
    }
    bool io = false;
    int mb;
    cinfo_t sp = char_info(m, " ", " " + 1, &mb, &io);
    m->space = sp.type;
    if (io) {
        goto bad;
    }
    *out = m;
    return JM_OK;
bad:
    hal_fs_close(m->fd);
    return JM_BAD_FILE;
}

void jm_close(jm_t *m)
{
    if (m && m->fd >= 0) {
        hal_fs_close(m->fd);
        m->fd = -1;
    }
}

/* ---- A sentence ---------------------------------------------------------------------- */

int jm_begin(jm_t *m, const char *text, int len)
{
    m->nwords = 0;
    m->nnodes = 0;
    m->done = false;
    if (len > JM_TEXT_MAX) {
        m->len = 0;
        return JM_TOO_LONG;
    }
    memcpy(m->text, text, (size_t)len);
    memset(m->text + len, 0, 8); /* MeCab reads a character past the end */
    m->len = len;
    m->pos = 0;
    for (int i = 0; i <= len; i++) {
        m->begin_list[i] = m->end_list[i] = NONE;
    }
    int bos = new_node(m); /* BOS: no cost, connection ids 0 */
    m->end_list[0] = (uint16_t)bos;
    return JM_OK;
}

/* The words of the cheapest path, as MeCab prints them for Open JTalk. */
static int finish(jm_t *m, int eos)
{
    uint16_t path[NODES / 4];
    int n = 0;
    for (int i = m->node[eos].prev; i != NONE && i != 0; i = m->node[i].prev) {
        if (n >= (int)(sizeof(path) / sizeof(path[0]))) {
            return JM_FULL;
        }
        path[n++] = (uint16_t)i;
    }
    int o = 0;
    for (int k = n - 1; k >= 0; k--) {
        const node_t *nd = &m->node[path[k]];
        const dic_t *d = nd->unk ? &m->unk : &m->sys;
        if (o + nd->len + 2 + FEATURE_MAX > OUT_MAX) {
            return JM_FULL;
        }
        m->word_at[m->nwords++] = (uint16_t)o;
        memcpy(m->out + o, m->text + nd->pos, nd->len);
        o += nd->len;
        m->out[o++] = ',';
        /* the features, up to their NUL, a page at a time */
        uint32_t at = d->feat + nd->feature;
        for (;;) {
            char buf[64];
            uint32_t take = sizeof(buf);
            if (!get(m, at, buf, take)) {
                return JM_IO;
            }
            char *z = memchr(buf, 0, take);
            uint32_t k2 = z ? (uint32_t)(z - buf) : take;
            if (o + (int)k2 + 1 > OUT_MAX) {
                return JM_FULL;
            }
            memcpy(m->out + o, buf, k2);
            o += (int)k2;
            at += k2;
            if (z) {
                break;
            }
        }
        m->out[o++] = '\0';
    }
    return JM_OK;
}

int jm_step(jm_t *m)
{
    if (m->done) {
        return 0;
    }
    bool io = false, full = false;
    while (m->pos < m->len && m->end_list[m->pos] == NONE) {
        m->pos++; /* nothing ends here (inside a character) */
    }
    if (m->pos < m->len) {
        int r = lookup(m, m->text + m->pos, m->text + m->len, &io, &full);
        if (io) {
            return JM_IO;
        }
        if (full) {
            return JM_FULL;
        }
        m->begin_list[m->pos] = (uint16_t)r;
        int err = connect(m, m->pos, r);
        if (err) {
            return err;
        }
        m->pos++;
        return 1;
    }
    /* the end: EOS joins the words ending last, then the path back */
    int eos = new_node(m);
    if (eos < 0) {
        return JM_FULL;
    }
    for (int p = m->len; p >= 0; p--) {
        if (m->end_list[p] != NONE) {
            int err = connect(m, p, eos);
            if (err) {
                return err;
            }
            break;
        }
    }
    int err = finish(m, eos);
    if (err) {
        return err;
    }
    m->done = true;
    return 0;
}

int jm_words(const jm_t *m)
{
    return m->done ? m->nwords : 0;
}

const char *jm_word(const jm_t *m, int i)
{
    return i >= 0 && i < m->nwords ? m->out + m->word_at[i] : "";
}

void jm_stats(const jm_t *m, uint32_t *reads, uint32_t *hits)
{
    *reads = m->reads;
    *hits = m->hits;
}
