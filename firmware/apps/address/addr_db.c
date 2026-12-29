#include "apps/address/addr_db.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "apps/address/bday.h"
#include "hal.h"
#include "os/alertsnd.h"
#include "os/dbindex.h"
#include "os/fs.h"
#include "os/late.h"
#include "os/os.h"
#include "os/recid.h"
#include "os/seal.h"
#include "os/strpool.h"
#include "os/vtext.h"
#include "ui/textcmp.h"

#define TAG "address"

#define LINE_CAP  3072 /* sealed values are a third longer (os/seal.h) */
#define ARENA_CAP 3072 /* one card's field values while it is read */
#define PARAM_MAX 80
#define CARD_RG   48 /* separate runs of kept lines in one card (more: view only) */
#define COPY_CAP  (8 * 1024) /* unchanged cards are copied this much at once */
#define CACHE_N   4  /* cards read from the file and kept */
#define EDIT_MAX  (128 * 1024) /* changed cards' text until they are saved */
#define IDX_NAME  "contacts"
#define IDX_TAG   DBX_TAG(2, sizeof(addr_rec_t)) /* 2: with birthdays */

/* Properties whose parameters are kept, stored after the fields. */
enum {
    P_N,
    P_FN,
    P_ORG,
    P_TITLE,
    P_WORK,
    P_HOME,
    P_MOBILE,
    P_EMAIL,
    P_OTHER,
    P_ADR,
    P_NOTE,
    P_UID,
    P_BDAY, /* only of text that is no date */
    P_COUNT
};
#define RUN_LEN (ADDR_FIELDS + P_COUNT)

/* Index strings of every card. */
enum { L_LAST, L_FIRST, L_COMPANY, L_PHONE, L_KIND, L_BDAY, L_COUNT };

typedef struct {
    uint32_t off, len;
} range_t;

/* One card as read from the file. */
typedef struct {
    const char *val[ADDR_FIELDS];
    const char *par[P_COUNT];
    char *arena;
    int used;
    bool full;
    bool priv;    /* CLASS other than PUBLIC */
    bool had_uid; /* a UID line, used or kept as is */
    uint8_t flags;
    uint32_t raw_off, raw_len;
    uint16_t begin_len;
    range_t rg[CARD_RG]; /* kept lines */
    int rg_n;
} card_t;

typedef struct {
    uint32_t off; /* raw_off of the card held, or UINT32_MAX */
    card_t c;
} cached_t;

static struct {
    char *copy; /* COPY_CAP bytes, for saving */
    addr_rec_t *rec;
    int n, cap;
    int32_t *order; /* record indexes in name order */
    range_t *rg;    /* changed cards' kept lines */
    int rg_n, rg_cap;
    sp_t pool; /* index strings (L_*) */
    sp_t edit; /* changed cards' full text */
    char *line;
    char *arena;
    card_t *scan; /* the card being read while loading */
    cached_t *cache;
    int cache_next;
    vt_reader_t rd;   /* the file, kept open between card reads (addr_db_close) */
    bool rd_open;
    uint32_t rd_next; /* where the reader is: just after the last card it read */
    uint32_t seed[4]; /* IDs of cards that have none yet (recid_from_seed, by file offset) */
    bool writable, had_file;
    unsigned seal_gen; /* the key (seal_generation) private cards' index strings are from */
    bool seal_write;   /* writing the file: private cards sealed (not for a beam) */
} s;

static void cache_flush(void)
{
    for (int i = 0; s.cache && i < CACHE_N; i++) {
        s.cache[i].off = UINT32_MAX;
    }
}

static card_t *card_at(int rec);

void addr_db_close(void)
{
    if (s.rd_open) {
        vt_close(&s.rd);
        s.rd_open = false;
    }
}

/* ---- Names and order ------------------------------------------------------------------- */

static char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static int icmp(const char *a, const char *b)
{
    while (*a && lower(*a) == lower(*b)) {
        a++;
        b++;
    }
    return (unsigned char)lower(*a) - (unsigned char)lower(*b);
}

static void seal_sync(void);

static const char *list_str(int rec, int l)
{
    seal_sync();
    return sp_get(&s.pool, s.rec[rec].list, l);
}

/* String i of a card's full run (ADDR_FIELDS fields, then P_COUNT parameters). */
static const char *run_get(int rec, int i)
{
    seal_sync();
    const addr_rec_t *r = &s.rec[rec];
    if (r->text != SP_NONE) {
        return sp_get(&s.edit, r->text, i);
    }
    switch (i) {
    case ADDR_LAST:
        return list_str(rec, L_LAST);
    case ADDR_FIRST:
        return list_str(rec, L_FIRST);
    case ADDR_COMPANY:
        return list_str(rec, L_COMPANY);
    case ADDR_BDAY:
        return list_str(rec, L_BDAY);
    default:
        break;
    }
    const card_t *c = card_at(rec);
    if (!c) {
        return "";
    }
    const char *v = i < ADDR_FIELDS ? c->val[i] : c->par[i - ADDR_FIELDS];
    return v ? v : "";
}

static const char *field(int rec, int f)
{
    return run_get(rec, f);
}

static const char *param(int rec, int p)
{
    return run_get(rec, ADDR_FIELDS + p);
}

/* Sort key: last name, else company, else first name. */
static const char *key1(int rec)
{
    const char *last = list_str(rec, L_LAST);
    if (*last) {
        return last;
    }
    const char *co = list_str(rec, L_COMPANY);
    return *co ? co : list_str(rec, L_FIRST);
}

static int rec_cmp(int a, int b)
{
    const char *ka = key1(a), *kb = key1(b);
    /* Unnamed cards go last. */
    if (!*ka != !*kb) {
        return *ka ? -1 : 1;
    }
    int c = ui_str_collate(ka, kb); /* é with e, not after z */
    if (c == 0) {
        c = ui_str_collate(list_str(a, L_FIRST), list_str(b, L_FIRST));
    }
    return c != 0 ? c : a - b;
}

static int order_cmp(const void *a, const void *b)
{
    return rec_cmp(*(const int32_t *)a, *(const int32_t *)b);
}

static void sort_order(void)
{
    for (int i = 0; i < s.n; i++) {
        s.order[i] = i;
    }
    qsort(s.order, (size_t)s.n, sizeof(s.order[0]), order_cmp);
}

void addr_db_name(int rec, char *out, int cap)
{
    if (rec < 0 || rec >= s.n) {
        snprintf(out, (size_t)cap, "-Unnamed-");
        return;
    }
    const char *last = field(rec, ADDR_LAST), *first = field(rec, ADDR_FIRST);
    if (*last && *first) {
        snprintf(out, (size_t)cap, "%s, %s", last, first);
    } else if (*last || *first) {
        snprintf(out, (size_t)cap, "%s", *last ? last : first);
    } else if (*field(rec, ADDR_COMPANY)) {
        snprintf(out, (size_t)cap, "%s", field(rec, ADDR_COMPANY));
    } else {
        snprintf(out, (size_t)cap, "-Unnamed-");
    }
}

const char *addr_db_list_phone(int rec, char *kind)
{
    if (rec < 0 || rec >= s.n) {
        *kind = 0;
        return "";
    }
    if (s.rec[rec].text != SP_NONE) {
        static const struct {
            int f;
            char k;
        } order[] = {{ADDR_WORK, 'W'},
                     {ADDR_MOBILE, 'M'},
                     {ADDR_HOME, 'H'},
                     {ADDR_EMAIL, 'E'},
                     {ADDR_OTHER, 'O'}};
        for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
            const char *v = field(rec, order[i].f);
            if (*v) {
                *kind = order[i].k;
                return v;
            }
        }
        *kind = 0;
        return "";
    }
    *kind = list_str(rec, L_KIND)[0];
    return list_str(rec, L_PHONE);
}

const char *addr_db_bday(int rec)
{
    return rec >= 0 && rec < s.n ? list_str(rec, L_BDAY) : "";
}

int addr_db_sorted(int pos)
{
    return (pos >= 0 && pos < s.n) ? s.order[pos] : -1;
}

int addr_db_pos(int rec)
{
    for (int i = 0; i < s.n; i++) {
        if (s.order[i] == rec) {
            return i;
        }
    }
    return -1;
}

int addr_db_lookup(const char *prefix)
{
    for (int i = 0; i < s.n; i++) {
        const char *k = key1(s.order[i]);
        if (ui_str_starts(k, prefix, NULL)) { /* "zol" finds "Žołądź" */
            return i;
        }
        if (*k && ui_str_collate(k, prefix) > 0) {
            return i; /* past where it would be: the nearest */
        }
    }
    return s.n - 1;
}

/* ---- Reading --------------------------------------------------------------------------- */

static const char *arena_put(card_t *c, const char *src, int len)
{
    if (c->used + len + 1 > ARENA_CAP) {
        c->full = true;
        return NULL;
    }
    char *p = c->arena + c->used;
    memcpy(p, src, (size_t)len);
    p[len] = '\0';
    c->used += len + 1;
    return p;
}

static bool arena_text(card_t *c, int f, const char *escaped)
{
    char *dst = c->arena + c->used;
    int room = ARENA_CAP - c->used;
    int len = room > 0 ? vt_unescape(escaped, dst, room) : -1;
    if (len < 0) {
        c->full = true;
        return false;
    }
    c->val[f] = dst;
    c->used += len + 1;
    return true;
}

static bool arena_comp(card_t *c, int f, const char *value, int index)
{
    char *dst = c->arena + c->used;
    int room = ARENA_CAP - c->used;
    int len = room > 0 ? vt_component(value, index, dst, room) : -1;
    if (len < 0) {
        c->full = true;
        return false;
    }
    c->val[f] = dst;
    c->used += len + 1;
    return true;
}

static bool set_param(card_t *c, int p, const char *params)
{
    int len = (int)strlen(params);
    if (len >= PARAM_MAX) {
        return false;
    }
    c->par[p] = arena_put(c, params, len);
    return c->par[p] != NULL;
}

/* Which phone field a TEL goes to. */
static int tel_field(const char *params)
{
    if (vt_has_type(params, "CELL") || vt_has_type(params, "MOBILE")) {
        return ADDR_MOBILE;
    }
    if (vt_has_type(params, "FAX") || vt_has_type(params, "PAGER")) {
        return ADDR_OTHER;
    }
    if (vt_has_type(params, "WORK")) {
        return ADDR_WORK;
    }
    if (vt_has_type(params, "HOME")) {
        return ADDR_HOME;
    }
    return ADDR_OTHER;
}

static int tel_param(int f)
{
    switch (f) {
    case ADDR_WORK:
        return P_WORK;
    case ADDR_HOME:
        return P_HOME;
    case ADDR_MOBILE:
        return P_MOBILE;
    default:
        return P_OTHER;
    }
}

/* Applies one property. False = not used (kept as a raw line). */
static bool card_prop(card_t *c, vt_reader_t *r)
{
    const char *n = r->name;
    char enc[24];
    if (r->bad || vt_param(r->params, "ENCODING", enc, sizeof(enc))) {
        return false; /* quoted-printable / base64: kept as is */
    }
    if (vt_param(r->params, "CHARSET", enc, sizeof(enc)) && icmp(enc, "UTF-8") != 0 &&
        icmp(enc, "US-ASCII") != 0) {
        return false;
    }
    int used = c->used;
    bool ok = true;
    if (!strcmp(n, "N") && !c->val[ADDR_LAST]) {
        static const int f[5] = {ADDR_LAST, ADDR_FIRST, ADDR_MIDDLE, ADDR_PREFIX, ADDR_SUFFIX};
        for (int i = 0; i < 5 && ok; i++) {
            ok = arena_comp(c, f[i], r->value, i);
        }
        ok = ok && set_param(c, P_N, r->params);
    } else if (!strcmp(n, "FN") && !c->val[ADDR_FN]) {
        ok = arena_text(c, ADDR_FN, r->value) && set_param(c, P_FN, r->params);
    } else if (!strcmp(n, "ORG") && !c->val[ADDR_COMPANY]) {
        ok = arena_comp(c, ADDR_COMPANY, r->value, 0);
        /* Units stay escaped: written back as they were. */
        const char *p = r->value;
        while (*p && *p != ';') {
            p += (*p == '\\' && p[1]) ? 2 : 1;
        }
        if (ok && *p == ';') {
            c->val[ADDR_ORG_REST] = arena_put(c, p + 1, (int)strlen(p + 1));
            ok = c->val[ADDR_ORG_REST] != NULL;
        }
        ok = ok && set_param(c, P_ORG, r->params);
    } else if (!strcmp(n, "TITLE") && !c->val[ADDR_TITLE]) {
        ok = arena_text(c, ADDR_TITLE, r->value) && set_param(c, P_TITLE, r->params);
    } else if (!strcmp(n, "TEL")) {
        int f = tel_field(r->params);
        if (c->val[f]) {
            f = ADDR_OTHER; /* its slot is taken: try Other */
        }
        if (c->val[f]) {
            return false;
        }
        const char *v = r->value;
        if (!strncmp(v, "tel:", 4)) {
            v += 4; /* vCard 4 URI; put back on saving when VALUE=uri */
        }
        ok = arena_text(c, f, v) && set_param(c, tel_param(f), r->params);
    } else if (!strcmp(n, "EMAIL") && !c->val[ADDR_EMAIL]) {
        ok = arena_text(c, ADDR_EMAIL, r->value) && set_param(c, P_EMAIL, r->params);
    } else if (!strcmp(n, "ADR") && !c->val[ADDR_STREET]) {
        static const int f[7] = {ADDR_POBOX, ADDR_EXT, ADDR_STREET, ADDR_CITY,
                                 ADDR_STATE, ADDR_ZIP, ADDR_COUNTRY};
        for (int i = 0; i < 7 && ok; i++) {
            ok = arena_comp(c, f[i], r->value, i);
        }
        ok = ok && set_param(c, P_ADR, r->params);
    } else if (!strcmp(n, "VERSION") && !c->val[ADDR_VERSION] && strlen(r->value) < 8) {
        c->val[ADDR_VERSION] = arena_put(c, r->value, (int)strlen(r->value));
        ok = c->val[ADDR_VERSION] != NULL;
    } else if (!strcmp(n, "UID") && !c->val[ADDR_UID] && strlen(r->value) < RECID_MAX) {
        /* Raw: written back exactly (a vCard 4 URN, or text). */
        c->val[ADDR_UID] = arena_put(c, r->value, (int)strlen(r->value));
        ok = c->val[ADDR_UID] != NULL && set_param(c, P_UID, r->params);
    } else if (!strcmp(n, "REV") && !c->val[ADDR_REV] && strlen(r->value) < 40) {
        c->val[ADDR_REV] = arena_put(c, r->value, (int)strlen(r->value));
        ok = c->val[ADDR_REV] != NULL; /* rewritten when the card changes */
    } else if (!strcmp(n, "CLASS")) {
        c->priv = icmp(r->value, "PUBLIC") != 0; /* PRIVATE, CONFIDENTIAL */
        return true;                             /* written back from the flag */
    } else if (!strcmp(n, "BDAY") && !c->val[ADDR_BDAY] && strlen(r->value) < 60) {
        int y, m, d;
        char v[16], omit[8];
        if (bday_parse(r->value, &y, &m, &d)) {
            if (vt_param(r->params, "X-APPLE-OMIT-YEAR", omit, sizeof(omit)) && atoi(omit) == y) {
                y = 0; /* "1604" there means no year */
            }
            bday_format(y, m, d, v, sizeof(v));
            ok = arena_text(c, ADDR_BDAY, v);
        } else {
            ok = arena_text(c, ADDR_BDAY, r->value) && set_param(c, P_BDAY, r->params);
        }
    } else if (!strcmp(n, "NOTE") && !c->val[ADDR_NOTE]) {
        ok = arena_text(c, ADDR_NOTE, r->value) && set_param(c, P_NOTE, r->params);
    } else if (!strcmp(n, "X-ALMANAC-RINGTONE") && !c->val[ADDR_RINGTONE] &&
               strlen(r->value) < ALERTSND_SPEC) {
        ok = arena_text(c, ADDR_RINGTONE, r->value); /* our own: docs/alert-sounds.md */
    } else if (!strcmp(n, "X-ALMANAC-TEXTTONE") && !c->val[ADDR_TEXTTONE] &&
               strlen(r->value) < ALERTSND_SPEC) {
        ok = arena_text(c, ADDR_TEXTTONE, r->value);
    } else {
        return false;
    }
    if (!ok) {
        /* Did not fit: forget what it set and keep the line as it is. */
        for (int i = 0; i < ADDR_FIELDS; i++) {
            if (c->val[i] && c->val[i] >= c->arena + used) {
                c->val[i] = NULL;
            }
        }
        for (int i = 0; i < P_COUNT; i++) {
            if (c->par[i] && c->par[i] >= c->arena + used) {
                c->par[i] = NULL;
            }
        }
        c->used = used;
        return false;
    }
    return true;
}

static void keep(card_t *c, uint32_t off, uint32_t len)
{
    if (c->rg_n > 0 && c->rg[c->rg_n - 1].off + c->rg[c->rg_n - 1].len == off) {
        c->rg[c->rg_n - 1].len += len;
    } else if (c->rg_n < CARD_RG) {
        c->rg[c->rg_n++] = (range_t){off, len};
    } else {
        c->flags |= ADDR_F_LOCKED; /* cannot be rewritten: kept as it is, view only */
    }
}

/* Reads one card (BEGIN line read) into c (whose arena is set). 0, or -1 if broken. */
static int read_card(vt_reader_t *r, card_t *c)
{
    char *arena = c->arena;
    memset(c, 0, sizeof(*c));
    c->arena = arena;
    c->raw_off = r->start;
    c->begin_len = (uint16_t)(r->end - r->start);
    if (!vt_line_crlf(r)) {
        c->flags |= ADDR_F_LF;
    }
    int depth = 0;
    uint32_t sub = 0;
    bool ended = false;
    while (vt_next(r)) {
        if (depth > 0) {
            if (!r->truncated && !strcmp(r->name, "BEGIN")) {
                depth++;
            } else if (!r->truncated && !strcmp(r->name, "END") && --depth == 0) {
                keep(c, sub, r->end - sub);
            }
            continue;
        }
        if (vt_is_end(r, "VCARD")) {
            ended = true;
            break;
        }
        if (!r->truncated && !strcmp(r->name, "BEGIN")) {
            depth = 1; /* nested (vCard 2.1 AGENT): kept as is */
            sub = r->start;
            continue;
        }
        if (!strcmp(r->name, "UID")) {
            c->had_uid = true;
        }
        if (r->sealed) {
            c->flags |= ADDR_F_SHUT; /* the key is not unlocked: its value reads "" */
        }
        if (r->truncated || !card_prop(c, r)) {
            /* A single-valued property we could not use (too long, quoted-printable...)
             * would be written twice if the card were edited: make it view-only. */
            static const struct {
                const char *name;
                int f;
            } single[] = {{"N", ADDR_LAST},      {"FN", ADDR_FN},     {"ORG", ADDR_COMPANY},
                          {"TITLE", ADDR_TITLE}, {"NOTE", ADDR_NOTE}, {"ADR", ADDR_STREET}};
            for (size_t i = 0; i < sizeof(single) / sizeof(single[0]); i++) {
                if (!strcmp(r->name, single[i].name) && !c->val[single[i].f]) {
                    c->flags |= ADDR_F_LOCKED;
                }
            }
            c->full = false;
            keep(c, r->start, r->end - r->start);
        }
    }
    if (!ended) {
        return -1;
    }
    c->raw_len = r->end - c->raw_off;
    if (c->priv) {
        c->flags |= ADDR_F_PRIVATE;
    }
    if (!c->had_uid) {
        c->flags |= ADDR_F_NEWUID; /* an older card: given an ID in the index */
    }
    return 0;
}

/* The ID a card without one gets (the same each time while the index is kept). */
static void new_uid(uint32_t raw_off, char *out, int cap)
{
    recid_from_seed(s.seed, raw_off, out, (size_t)cap);
}

/* The index strings of a card. SP_NONE if full. */
static uint32_t add_list(const char *const *v)
{
    static const struct {
        int f;
        char k;
    } order[] = {{ADDR_WORK, 'W'},
                 {ADDR_MOBILE, 'M'},
                 {ADDR_HOME, 'H'},
                 {ADDR_EMAIL, 'E'},
                 {ADDR_OTHER, 'O'}};
    const char *phone = "";
    char kind[2] = {0, 0};
    for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); i++) {
        if (v[order[i].f] && *v[order[i].f]) {
            phone = v[order[i].f];
            kind[0] = order[i].k;
            break;
        }
    }
    const char *run[L_COUNT] = {v[ADDR_LAST], v[ADDR_FIRST], v[ADDR_COMPANY], phone, kind,
                                v[ADDR_BDAY]};
    return sp_add(&s.pool, run, L_COUNT);
}

/* Adds the card just read as a record. False if memory is full. */
static bool add_scanned(const card_t *c)
{
    if (s.n >= s.cap) {
        return false;
    }
    addr_rec_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.raw_off = c->raw_off;
    rec.raw_len = c->raw_len;
    rec.begin_len = c->begin_len;
    rec.flags = c->flags;
    rec.text = SP_NONE;
    rec.list = add_list(c->val);
    if (rec.list == SP_NONE) {
        return false;
    }
    s.rec[s.n++] = rec;
    return true;
}

/* An unchanged card read from the file (cached), or NULL if it cannot be read. */
static card_t *card_at(int rec)
{
    uint32_t off = s.rec[rec].raw_off;
    for (int i = 0; i < CACHE_N; i++) {
        if (s.cache[i].off == off) {
            return &s.cache[i].c;
        }
    }
    cached_t *e = &s.cache[s.cache_next];
    s.cache_next = (s.cache_next + 1) % CACHE_N;
    e->off = UINT32_MAX;
    if (!s.rd_open) {
        if (vt_open(&s.rd, ADDR_FILE, s.line, LINE_CAP) < 0) {
            return NULL;
        }
        s.rd_open = true;
        s.rd_next = 0;
    }
    /* Reading cards in file order is one pass through the file. */
    vt_reader_t *r = &s.rd;
    bool ok = (off == s.rd_next || vt_seek(r, off) == 0) && vt_next(r) &&
              vt_is_begin(r, "VCARD") && r->start == off && read_card(r, &e->c) == 0;
    s.rd_next = ok ? r->end : UINT32_MAX;
    if (ok && (e->c.flags & ADDR_F_NEWUID)) {
        char id[RECID_LEN + 1];
        new_uid(off, id, sizeof(id));
        e->c.val[ADDR_UID] = arena_put(&e->c, id, RECID_LEN);
        ok = e->c.val[ADDR_UID] != NULL;
    }
    if (!ok) {
        LOG_W(TAG, "card at %u could not be read again", (unsigned)off);
        return NULL;
    }
    e->off = off;
    return &e->c;
}

/* After an unlock, or the key forgotten: private cards' index strings and flags read again
 * from the file, opened now (or shut). Unchanged cards only; the order follows. */
static void seal_sync(void)
{
    unsigned gen = seal_generation();
    if (s.seal_gen == gen || !s.cache) {
        return;
    }
    s.seal_gen = gen; /* first: what follows reads list strings too */
    cache_flush();
    bool any = false;
    for (int i = 0; i < s.n; i++) {
        addr_rec_t *r = &s.rec[i];
        if (!(r->flags & ADDR_F_PRIVATE) || r->text != SP_NONE || !r->raw_len) {
            continue;
        }
        const card_t *c = card_at(i);
        uint32_t list = c ? add_list(c->val) : SP_NONE;
        if (list != SP_NONE) {
            r->list = list;
            r->flags = (uint8_t)((r->flags & ~ADDR_F_SHUT) | (c->flags & ADDR_F_SHUT));
            any = true;
        }
    }
    if (any) {
        sort_order();
    }
}

/* ---- Database -------------------------------------------------------------------------- */

bool addr_db_init(void)
{
    addr_db_close();
    memset(&s, 0, sizeof(s));
    s.copy = os_app_alloc_raw(COPY_CAP);
    s.line = os_app_alloc_raw(LINE_CAP);
    s.scan = os_app_alloc(sizeof(card_t));
    s.cache = os_app_alloc(CACHE_N * sizeof(cached_t));
    char *arenas = os_app_alloc((CACHE_N + 1) * ARENA_CAP);
    size_t room = os_app_heap_free();
    if (!s.line || !s.scan || !s.cache || !arenas || room < 16384) {
        return false;
    }
    s.scan->arena = arenas;
    for (int i = 0; i < CACHE_N; i++) {
        s.cache[i].c.arena = arenas + (i + 1) * ARENA_CAP;
    }
    cache_flush();
    room -= 256;
    s.edit.cap = (uint32_t)(room / 8 < EDIT_MAX ? room / 8 : EDIT_MAX);
    s.edit.buf = os_app_alloc_raw(s.edit.cap);
    s.rg_cap = (int)(room / 64 / sizeof(range_t));
    s.rg = os_app_alloc_raw((size_t)s.rg_cap * sizeof(range_t));
    room = os_app_heap_free() - 64;
    /* A record and its place in the order, plus about 40 bytes of index strings. */
    s.cap = (int)(room / (sizeof(addr_rec_t) + sizeof(int32_t) + 40));
    s.rec = os_app_alloc_raw((size_t)s.cap * sizeof(addr_rec_t));
    s.order = os_app_alloc_raw((size_t)s.cap * sizeof(int32_t));
    s.pool.cap = (uint32_t)os_app_heap_free() - 16;
    s.pool.buf = os_app_alloc_raw(s.pool.cap);
    s.writable = s.pool.buf && s.edit.buf && s.rg;
    return s.writable;
}

typedef struct {
    uint32_t n, pool_len;
    uint32_t seed[4];
} idx_meta_t;

static void index_save(void)
{
    dbx_stamp_t st;
    if (dbx_stamp(ADDR_FILE, &st) < 0) {
        return;
    }
    /* With encryption on, private cards' names never go into the index: saved blank and
     * shut, read again from the card after an unlock (seal_sync). */
    if (seal_enabled()) {
        static const char *const blank[L_COUNT] = {"", "", "", "", "", ""};
        uint32_t none = SP_NONE;
        for (int i = 0; i < s.n; i++) {
            addr_rec_t *r = &s.rec[i];
            if ((r->flags & ADDR_F_PRIVATE) && r->text == SP_NONE) {
                if (none == SP_NONE && (none = sp_add(&s.pool, blank, L_COUNT)) == SP_NONE) {
                    return; /* no room for even that: no index this time */
                }
                r->list = none;
                r->flags |= ADDR_F_SHUT;
            }
        }
        if (none != SP_NONE) {
            s.seal_gen = 0; /* names and flags read again when next asked for */
        }
    }
    idx_meta_t m = {(uint32_t)s.n, s.pool.len, {s.seed[0], s.seed[1], s.seed[2], s.seed[3]}};
    dbx_part_t parts[] = {
        {&m, sizeof(m)},
        {s.rec, (uint32_t)s.n * sizeof(addr_rec_t)},
        {s.order, (uint32_t)s.n * sizeof(int32_t)},
        {s.pool.buf, s.pool.len},
    };
    int rc = dbx_save_later(IDX_NAME, IDX_TAG, &st, parts, 4);
    if (rc < 0) {
        LOG_W(TAG, "index not saved (%d)", rc);
    }
}

/* Loads the saved index. Returns the file offset to read new cards from (the index's
 * size of the file; 0 if none are new), or -1 if there is no usable index. */
static int64_t index_load(void)
{
    dbx_stamp_t st;
    dbx_reader_t r;
    if (dbx_stamp(ADDR_FILE, &st) < 0 || dbx_open(&r, IDX_NAME, IDX_TAG, &st) < 0) {
        return -1;
    }
    idx_meta_t m;
    bool ok = r.n == 4 && dbx_read(&r, &m, sizeof(m)) == 0 && m.n <= (uint32_t)s.cap &&
              m.pool_len <= s.pool.cap && dbx_read(&r, s.rec, m.n * sizeof(addr_rec_t)) == 0 &&
              dbx_read(&r, s.order, m.n * sizeof(int32_t)) == 0 &&
              dbx_read(&r, s.pool.buf, m.pool_len) == 0;
    ok = dbx_close(&r) && ok;
    if (!ok) {
        return -1;
    }
    s.n = (int)m.n;
    s.pool.len = m.pool_len;
    memcpy(s.seed, m.seed, sizeof(s.seed));
    return r.grown_from;
}

int addr_db_load(void)
{
    addr_db_close();
    s.n = s.rg_n = 0;
    s.pool.len = s.edit.len = 0;
    s.had_file = false;
    cache_flush();
    s.writable = s.pool.buf && s.edit.buf && s.rg;
    if (!s.writable) {
        return 0;
    }
    vt_reader_t r;
    int rc = vt_open(&r, ADDR_FILE, s.line, LINE_CAP);
    if (rc == HAL_FS_ENOENT) {
        return 0;
    }
    if (rc < 0) {
        LOG_E(TAG, "cannot read %s (%d); read-only", ADDR_FILE, rc);
        s.writable = false;
        return 0;
    }
    s.had_file = true;
    s.seal_gen = seal_generation(); /* cards scanned now are read with the key as it is */
    int64_t from = index_load();
    for (int i = 0; from >= 0 && i < s.n; i++) {
        if (s.rec[i].flags & ADDR_F_SHUT) {
            s.seal_gen = 0; /* the index has private cards blank: read them when asked for */
            break;
        }
    }
    if (from == 0) {
        vt_close(&r);
        LOG_I(TAG, "%d cards (index), %u of %u bytes", s.n, (unsigned)s.pool.len,
              (unsigned)s.pool.cap);
        return s.n;
    }
    if (from > 0 && vt_seek(&r, (uint32_t)from) < 0) {
        from = -1;
    }
    if (from < 0) {
        s.n = 0;
        s.pool.len = 0;
        for (int i = 0; i < 4; i++) {
            s.seed[i] = hal_random();
        }
    }
    int err = 0;
    while (!err && vt_next(&r)) {
        if (!vt_is_begin(&r, "VCARD")) {
            err = -1; /* something that is not a card: do not touch the file */
        } else if (read_card(&r, s.scan) < 0) {
            err = -1;
        } else if (!add_scanned(s.scan)) {
            err = -2;
        }
    }
    vt_close(&r);
    sort_order();
    if (err) {
        LOG_E(TAG, "%s %s; %d card(s) shown read-only", ADDR_FILE,
              err == -2 ? "does not fit in memory" : "is not a valid vCard file", s.n);
        s.writable = false;
        dbx_drop(IDX_NAME);
    } else {
        index_save();
    }
    LOG_I(TAG, "%d cards (%s), %u of %u bytes", s.n, from < 0 ? "read" : "index + new",
          (unsigned)s.pool.len, (unsigned)s.pool.cap);
    return s.n;
}

bool addr_db_writable(void)
{
    return s.writable;
}

int addr_db_count(void)
{
    seal_sync();
    return s.n;
}

const addr_rec_t *addr_db_get(int rec)
{
    return (rec >= 0 && rec < s.n) ? &s.rec[rec] : NULL;
}

const char *addr_db_field(int rec, int f)
{
    return (rec >= 0 && rec < s.n && f >= 0 && f < ADDR_FIELDS) ? field(rec, f) : "";
}

/* "Prefix First Middle Last Suffix", or the company. */
static void make_fn(const char *const *v, char *out, int cap)
{
    static const int order[5] = {ADDR_PREFIX, ADDR_FIRST, ADDR_MIDDLE, ADDR_LAST, ADDR_SUFFIX};
    int n = 0;
    out[0] = '\0';
    for (int i = 0; i < 5; i++) {
        const char *p = v[order[i]] ? v[order[i]] : "";
        if (*p && n < cap - 1) {
            n += snprintf(out + n, (size_t)(cap - n), "%s%s", n ? " " : "", p);
        }
    }
    if (!out[0]) {
        snprintf(out, (size_t)cap, "%s", v[ADDR_COMPANY] ? v[ADDR_COMPANY] : "");
    }
}

static bool store(addr_rec_t *rec, const char *const *fields, int old)
{
    /* An unchanged card's kept lines come along (they are written after the fields). */
    if (old >= 0 && s.rec[old].text == SP_NONE) {
        const card_t *c = card_at(old);
        if (!c || s.rg_n + c->rg_n > s.rg_cap) {
            return false;
        }
        rec->x_i = (uint32_t)s.rg_n;
        rec->x_n = (uint16_t)c->rg_n;
        memcpy(&s.rg[s.rg_n], c->rg, (size_t)c->rg_n * sizeof(range_t));
        s.rg_n += c->rg_n;
    }
    /* Copy the strings we keep first (they may be in the read cache). */
    static char keep_buf[1024];
    const char *run[RUN_LEN];
    int used = 0;
    for (int i = 0; i < RUN_LEN; i++) {
        const char *src = NULL;
        if (i < ADDR_EDIT_FIELDS) {
            src = fields[i];
            run[i] = src;
            continue;
        }
        if (old >= 0) {
            src = run_get(old, i);
        }
        int len = src ? (int)strlen(src) : 0;
        if (used + len + 1 > (int)sizeof(keep_buf)) {
            return false;
        }
        memcpy(keep_buf + used, src ? src : "", (size_t)len);
        keep_buf[used + len] = '\0';
        run[i] = keep_buf + used;
        used += len + 1;
    }
    /* A new card gets an ID; every change gets the time of the change. */
    char id[RECID_LEN + 1], rev[24];
    if (old < 0 || !*run[ADDR_UID]) {
        recid_new(id, sizeof(id));
        run[ADDR_UID] = id;
    }
    if (recid_format_basic(recid_now(), rev, sizeof(rev))) {
        run[ADDR_REV] = rev;
    }
    /* A name change rewrites the display name (FN). */
    bool renamed = old < 0;
    static const int names[] = {ADDR_LAST, ADDR_FIRST, ADDR_COMPANY};
    for (size_t k = 0; old >= 0 && k < sizeof(names) / sizeof(names[0]); k++) {
        const char *a = fields[names[k]] ? fields[names[k]] : "";
        renamed |= strcmp(a, field(old, names[k])) != 0;
    }
    char fn[160];
    if (renamed || !*run[ADDR_FN]) {
        make_fn(run, fn, sizeof(fn));
        run[ADDR_FN] = fn;
    }
    uint32_t off = sp_add(&s.edit, run, RUN_LEN);
    uint32_t list = off != SP_NONE ? add_list(run) : SP_NONE;
    if (list == SP_NONE) {
        return false;
    }
    rec->text = off;
    rec->list = list;
    rec->flags |= ADDR_F_DIRTY;
    return true;
}

bool addr_db_set(int rec, const char *const *fields)
{
    seal_sync();
    if (rec < 0 || rec >= s.n || (s.rec[rec].flags & ADDR_F_SHUT)) {
        return false; /* shut: its fields read "" */
    }
    bool same = true;
    for (int i = 0; i < ADDR_EDIT_FIELDS && same; i++) {
        same = !strcmp(fields[i] ? fields[i] : "", field(rec, i));
    }
    if (same) {
        return true; /* the file keeps the card as it was */
    }
    if (!store(&s.rec[rec], fields, rec)) {
        return false;
    }
    sort_order();
    return true;
}

void addr_db_set_private(int rec, bool priv)
{
    seal_sync();
    if (rec >= 0 && rec < s.n && priv != addr_db_private(rec) && !(s.rec[rec].flags & ADDR_F_SHUT)) {
        /* Same fields, new change time. */
        const char *cur[ADDR_EDIT_FIELDS];
        for (int i = 0; i < ADDR_EDIT_FIELDS; i++) {
            cur[i] = field(rec, i);
        }
        if (store(&s.rec[rec], cur, rec)) {
            s.rec[rec].flags ^= ADDR_F_PRIVATE;
        } else {
            LOG_W(TAG, "no memory to mark a card private");
        }
    }
}

int addr_db_reseal(void)
{
    seal_sync();
    int n = 0;
    for (int i = 0; i < s.n; i++) {
        addr_rec_t *r = &s.rec[i];
        if (!(r->flags & ADDR_F_PRIVATE)) {
            continue;
        }
        if (r->flags & ADDR_F_SHUT) {
            return -1; /* can't be opened: nothing is rewritten */
        }
        if (r->text == SP_NONE) {
            const char *cur[ADDR_EDIT_FIELDS];
            for (int f = 0; f < ADDR_EDIT_FIELDS; f++) {
                cur[f] = field(i, f);
            }
            if (!store(r, cur, i)) {
                return -1;
            }
        }
        n++;
    }
    return n;
}

bool addr_db_private(int rec)
{
    return rec >= 0 && rec < s.n && (s.rec[rec].flags & ADDR_F_PRIVATE);
}

int addr_db_add(const char *const *fields)
{
    if (s.n >= s.cap) {
        return -1;
    }
    addr_rec_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.text = SP_NONE;
    if (!store(&rec, fields, -1)) {
        return -1;
    }
    s.rec[s.n++] = rec;
    sort_order();
    return s.n - 1;
}

void addr_db_remove(int rec)
{
    if (rec >= 0 && rec < s.n) {
        memmove(&s.rec[rec], &s.rec[rec + 1], (size_t)(s.n - rec - 1) * sizeof(s.rec[0]));
        s.n--;
        sort_order();
    }
}

/* ---- Saving ---------------------------------------------------------------------------- */

static void prop_name(char *out, int cap, const char *name, const char *params,
                      const char *def_params)
{
    const char *p = *params ? params : def_params;
    snprintf(out, (size_t)cap, "%s%s%s", name, *p ? ";" : "", p);
}

static void write_card(fs_writer_t *w, vt_copy_t *c, int i)
{
    const addr_rec_t *rec = &s.rec[i];
    char name[PARAM_MAX + 16];
    vt_out_t o;
    /* VERSION first, then our fields (so the first TEL of each kind is ours again when
     * the file is read back), then the kept lines. */
    vt_put_raw(w, "BEGIN", "VCARD");
    vt_seal_record(s.seal_write && (rec->flags & ADDR_F_PRIVATE) && seal_enabled());
    vt_put_raw(w, "VERSION", *field(i, ADDR_VERSION) ? field(i, ADDR_VERSION) : "3.0");
    if (*field(i, ADDR_UID)) {
        prop_name(name, sizeof(name), "UID", param(i, P_UID), "");
        vt_put_raw(w, name, field(i, ADDR_UID));
    }
    /* N is required: last; first; middle; prefix; suffix. */
    prop_name(name, sizeof(name), "N", param(i, P_N), "");
    vt_begin(&o, w, name);
    static const int nf[5] = {ADDR_LAST, ADDR_FIRST, ADDR_MIDDLE, ADDR_PREFIX, ADDR_SUFFIX};
    for (int k = 0; k < 5; k++) {
        if (k) {
            vt_raw(&o, ";");
        }
        vt_text(&o, field(i, nf[k]));
    }
    vt_end(&o);
    prop_name(name, sizeof(name), "FN", param(i, P_FN), "");
    vt_put_text(w, name, field(i, ADDR_FN));
    if (*field(i, ADDR_COMPANY) || *field(i, ADDR_ORG_REST)) {
        prop_name(name, sizeof(name), "ORG", param(i, P_ORG), "");
        vt_begin(&o, w, name);
        vt_text(&o, field(i, ADDR_COMPANY));
        if (*field(i, ADDR_ORG_REST)) {
            vt_raw(&o, ";");
            vt_raw(&o, field(i, ADDR_ORG_REST));
        }
        vt_end(&o);
    }
    if (*field(i, ADDR_TITLE)) {
        prop_name(name, sizeof(name), "TITLE", param(i, P_TITLE), "");
        vt_put_text(w, name, field(i, ADDR_TITLE));
    }
    static const struct {
        int f, p;
        const char *prop, *def;
    } tels[] = {
        {ADDR_WORK, P_WORK, "TEL", "TYPE=WORK,VOICE"},
        {ADDR_HOME, P_HOME, "TEL", "TYPE=HOME,VOICE"},
        {ADDR_MOBILE, P_MOBILE, "TEL", "TYPE=CELL"},
        {ADDR_EMAIL, P_EMAIL, "EMAIL", "TYPE=INTERNET"},
        {ADDR_OTHER, P_OTHER, "TEL", ""},
    };
    for (size_t k = 0; k < sizeof(tels) / sizeof(tels[0]); k++) {
        const char *v = field(i, tels[k].f);
        if (!*v) {
            continue;
        }
        const char *par = param(i, tels[k].p);
        prop_name(name, sizeof(name), tels[k].prop, par, tels[k].def);
        char val[16];
        vt_begin(&o, w, name);
        if (tels[k].f != ADDR_EMAIL && vt_param(par, "VALUE", val, sizeof(val)) &&
            !strcmp(val, "uri")) {
            vt_raw(&o, "tel:");
        }
        vt_text(&o, v);
        vt_end(&o);
    }
    static const int af[7] = {ADDR_POBOX, ADDR_EXT, ADDR_STREET, ADDR_CITY,
                              ADDR_STATE, ADDR_ZIP, ADDR_COUNTRY};
    bool any = false;
    for (int k = 0; k < 7; k++) {
        any |= *field(i, af[k]) != '\0';
    }
    if (any) {
        prop_name(name, sizeof(name), "ADR", param(i, P_ADR), "TYPE=HOME");
        vt_begin(&o, w, name);
        for (int k = 0; k < 7; k++) {
            if (k) {
                vt_raw(&o, ";");
            }
            vt_text(&o, field(i, af[k]));
        }
        vt_end(&o);
    }
    if (*field(i, ADDR_BDAY)) {
        const char *b = field(i, ADDR_BDAY);
        int y, m, d;
        char v[16];
        if (!bday_parse(b, &y, &m, &d)) {
            prop_name(name, sizeof(name), "BDAY", param(i, P_BDAY), "");
            vt_put_text(w, name, b);
        } else {
            if (!y) {
                snprintf(v, sizeof(v), "--%02d%02d", m, d);
            } else if (!strcmp(field(i, ADDR_VERSION), "4.0")) {
                snprintf(v, sizeof(v), "%04d%02d%02d", y, m, d); /* its only form */
            } else {
                snprintf(v, sizeof(v), "%s", b);
            }
            vt_put_raw(w, "BDAY", v);
        }
    }
    if (*field(i, ADDR_NOTE)) {
        prop_name(name, sizeof(name), "NOTE", param(i, P_NOTE), "");
        vt_put_text(w, name, field(i, ADDR_NOTE));
    }
    if (*field(i, ADDR_RINGTONE)) {
        vt_put_text(w, "X-ALMANAC-RINGTONE", field(i, ADDR_RINGTONE));
    }
    if (*field(i, ADDR_TEXTTONE)) {
        vt_put_text(w, "X-ALMANAC-TEXTTONE", field(i, ADDR_TEXTTONE));
    }
    if (rec->flags & ADDR_F_PRIVATE) {
        vt_put_raw(w, "CLASS", "PRIVATE");
    }
    if (*field(i, ADDR_REV)) {
        vt_put_raw(w, "REV", field(i, ADDR_REV));
    }
    for (int k = 0; k < rec->x_n; k++) {
        const range_t *g = &s.rg[rec->x_i + k];
        if (seal_enabled()) { /* sealed or opened with the card */
            vt_copy_lines(c, w, ADDR_FILE, g->off, g->len, s.line, LINE_CAP);
        } else {
            vt_copy(c, w, g->off, g->len);
        }
    }
    vt_seal_record(false);
    vt_put_raw(w, "END", "VCARD");
}

/* An unchanged card as stored; one that had no UID gets its UID line after BEGIN. */
static void copy_card(fs_writer_t *w, vt_copy_t *c, int i)
{
    const addr_rec_t *rec = &s.rec[i];
    if (!(rec->flags & ADDR_F_NEWUID) || rec->begin_len >= rec->raw_len) {
        vt_copy(c, w, rec->raw_off, rec->raw_len);
        return;
    }
    vt_copy(c, w, rec->raw_off, rec->begin_len);
    char id[RECID_LEN + 1];
    new_uid(rec->raw_off, id, sizeof(id));
    fs_writer_puts(w, "UID:");
    fs_writer_puts(w, id);
    fs_writer_puts(w, rec->flags & ADDR_F_LF ? "\n" : "\r\n"); /* as the file has it */
    vt_copy(c, w, rec->raw_off + rec->begin_len, rec->raw_len - rec->begin_len);
}

/* Packs the index strings (changed cards leave their old ones behind). */
static int by_list(const void *a, const void *b)
{
    uint32_t x = s.rec[*(const int32_t *)a].list, y = s.rec[*(const int32_t *)b].list;
    return x < y ? -1 : x > y;
}

static void pack_pool(void)
{
    for (int i = 0; i < s.n; i++) {
        s.order[i] = i;
    }
    qsort(s.order, (size_t)s.n, sizeof(s.order[0]), by_list);
    uint32_t to = 0;
    for (int k = 0; k < s.n; k++) {
        addr_rec_t *r = &s.rec[s.order[k]];
        uint32_t from = r->list, end = from;
        for (int i = 0; i < L_COUNT; i++) {
            end += (uint32_t)strlen(s.pool.buf + end) + 1;
        }
        memmove(s.pool.buf + to, s.pool.buf + from, end - from);
        r->list = to;
        to += end - from;
    }
    s.pool.len = to;
    sort_order();
}

int addr_db_save(void)
{
    if (!s.writable) {
        return HAL_FS_EINVAL;
    }
    fs_mkdirs(FS_DATA_DIR);
    vt_copy_t c = {.fd = -1};
    if (s.had_file && vt_copy_open(&c, ADDR_FILE) < 0) {
        return HAL_FS_EIO;
    }
    /* Where each card lands in the new file (kept in rec until the write succeeds). */
    uint32_t *at = (uint32_t *)s.order; /* reused: sorted again below */
    fs_writer_t w;
    c.buf = s.copy;
    c.cap = s.copy ? COPY_CAP : 0;
    uint32_t run = 0, run_len = 0; /* unchanged cards next to each other, not copied yet */
    seal_sync();
    s.seal_write = true;
    if (late_writer_open(&w, ADDR_FILE) == 0) {
        for (int i = 0; i < s.n; i++) {
            const addr_rec_t *rec = &s.rec[i];
            bool same = rec->raw_len && !(rec->flags & (ADDR_F_DIRTY | ADDR_F_NEWUID));
            if (run_len && !(same && rec->raw_off == run + run_len)) {
                vt_copy(&c, &w, run, run_len);
                run_len = 0;
            }
            at[i] = w.total + run_len;
            if (same) {
                run = run_len ? run : rec->raw_off;
                run_len += rec->raw_len;
            } else if (rec->raw_len && (!(rec->flags & ADDR_F_DIRTY) || (rec->flags & ADDR_F_SHUT))) {
                copy_card(&w, &c, i); /* (a shut card's fields read "": never written from them) */
            } else {
                write_card(&w, &c, i);
            }
        }
        if (run_len) {
            vt_copy(&c, &w, run, run_len);
        }
    }
    s.seal_write = false;
    vt_copy_close(&c);
    addr_db_close(); /* before the new file replaces it */
    int rc = fs_writer_commit(&w);
    if (rc < 0) {
        sort_order();
        return rc;
    }
    /* The new file: every card is where it was written. Copied cards keep what the
     * index says (an added UID line only moves the rest); written ones are read again. */
    s.had_file = true;
    for (int i = 0; i < s.n; i++) {
        addr_rec_t *r = &s.rec[i];
        uint32_t next = i + 1 < s.n ? at[i + 1] : w.total;
        r->raw_off = at[i];
        r->raw_len = next - at[i];
        if (!(r->flags & ADDR_F_DIRTY)) {
            r->flags &= (uint8_t)~ADDR_F_NEWUID;
        }
    }
    cache_flush();
    bool ok = true;
    for (int i = 0; i < s.n && ok; i++) {
        addr_rec_t *r = &s.rec[i];
        if (r->flags & ADDR_F_DIRTY) {
            r->text = SP_NONE;
            const card_t *cd = card_at(i);
            ok = cd != NULL;
            if (ok) {
                r->flags = cd->flags;
                r->begin_len = cd->begin_len;
                r->list = add_list(cd->val);
                ok = r->list != SP_NONE && !(cd->flags & ADDR_F_NEWUID);
            }
        }
    }
    s.edit.len = 0;
    s.rg_n = 0;
    if (!ok) {
        addr_db_load(); /* should not happen: read it all again */
        return 0;
    }
    pack_pool();
    index_save();
    return 0;
}

/* ---- Beaming --------------------------------------------------------------------------- */

static bool s_keep; /* addr_db_export_kept: a shut card copied as stored */

bool addr_db_write(int rec, struct fs_writer *w)
{
    if (rec < 0 || rec >= s.n) {
        return false;
    }
    vt_copy_t c = {.fd = -1};
    if (s.had_file && vt_copy_open(&c, ADDR_FILE) < 0) {
        return false;
    }
    seal_sync();
    const addr_rec_t *r = &s.rec[rec];
    if ((r->flags & ADDR_F_SHUT) && s_keep && r->raw_len) {
        copy_card(w, &c, rec); /* sealed values as they are */
        vt_copy_close(&c);
        return true;
    }
    if (r->flags & ADDR_F_SHUT) {
        vt_copy_close(&c);
        return false; /* sealed, and the key is not unlocked */
    }
    if (r->raw_len && !(r->flags & ADDR_F_DIRTY) && !((r->flags & ADDR_F_PRIVATE) && seal_enabled())) {
        copy_card(w, &c, rec); /* exactly as stored: photo and all */
    } else {
        write_card(w, &c, rec);
    }
    vt_copy_close(&c);
    return true;
}

int addr_db_export(int rec, char *out, int cap)
{
    fs_writer_t w;
    fs_writer_open_mem(&w, out, cap);
    if (!addr_db_write(rec, &w)) {
        return -1;
    }
    int n = fs_writer_mem_end(&w);
    return n < 0 ? -1 : n;
}

int addr_db_export_kept(int rec, char *out, int cap)
{
    s_keep = true;
    int n = addr_db_export(rec, out, cap);
    s_keep = false;
    return n;
}

/* Is `line` (len bytes, no line break) this property, ignoring case? */
static bool line_is(const char *line, int len, const char *what)
{
    int k = (int)strlen(what);
    if (len < k) {
        return false;
    }
    for (int i = 0; i < k; i++) {
        if (lower(line[i]) != lower(what[i])) {
            return false;
        }
    }
    return true;
}

/* The value of a UID line ("UID:x" or "UID;params:x"), or NULL. */
static const char *uid_value(const char *line, int len)
{
    if (len < 4 || !line_is(line, len, "UID") || (line[3] != ':' && line[3] != ';')) {
        return NULL;
    }
    const char *colon = memchr(line, ':', (size_t)len);
    return colon ? colon + 1 : NULL;
}

/* Does the contacts file have a card with this UID? (Reads it line by line.) */
static bool file_has_uid(const char *uid, int uid_len)
{
    int fd = late_open(ADDR_FILE);
    if (fd < 0) {
        return false;
    }
    char chunk[256], l[RECID_MAX + 16];
    int ll = 0, n;
    bool found = false, skip = false;
    while (!found && (n = late_read(fd, chunk, sizeof(chunk))) > 0) {
        for (int i = 0; i < n && !found; i++) {
            char ch = chunk[i];
            if (ch == '\n') {
                if (!skip) {
                    const char *v = uid_value(l, ll);
                    found = v && (int)(l + ll - v) == uid_len && !memcmp(v, uid, (size_t)uid_len);
                }
                ll = 0;
                skip = false;
            } else if (ch != '\r') {
                if (ll < (int)sizeof(l)) {
                    l[ll++] = ch;
                } else {
                    skip = true; /* longer than any UID line we compare */
                }
            }
        }
    }
    late_close(fd);
    return found;
}

int addr_db_import(const char *text, int len)
{
    /* Exactly one card: BEGIN:VCARD first, END:VCARD last, no other BEGIN:VCARD. */
    int begins = 0;
    const char *first = NULL, *last = NULL;
    int first_len = 0, last_len = 0;
    for (const char *p = text, *end = text + len; p < end;) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        const char *le = nl ? nl : end;
        int n = (int)(le - p);
        if (n && p[n - 1] == '\r') {
            n--;
        }
        if (n > 0) {
            if (!first) {
                first = p;
                first_len = n;
            }
            last = p;
            last_len = n;
            begins += line_is(p, n, "BEGIN:VCARD");
        }
        p = nl ? nl + 1 : end;
    }
    if (begins != 1 || !first || !line_is(first, first_len, "BEGIN:VCARD") ||
        !line_is(last, last_len, "END:VCARD")) {
        LOG_W(TAG, "beamed contact is not one vCard; refused");
        return HAL_FS_EINVAL;
    }
    /* A card whose UID is already here (received twice, or a copy) gets a new UID. */
    const char *uid_line = NULL;
    int uid_line_len = 0;
    for (const char *p = text, *end = text + len; p < end && !uid_line;) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        int n = (int)((nl ? nl : end) - p);
        n -= n && p[n - 1] == '\r';
        const char *v = uid_value(p, n);
        if (v && file_has_uid(v, (int)(p + n - v))) {
            uid_line = p;
            uid_line_len = n;
        }
        p = nl ? nl + 1 : end;
    }
    addr_db_close(); /* the file is about to be replaced */
    late_settle(ADDR_FILE);
    dbx_stamp_t before;
    bool had = dbx_stamp(ADDR_FILE, &before) == 0;
    fs_mkdirs(FS_DATA_DIR);
    fs_writer_t w;
    if (fs_writer_open(&w, ADDR_FILE) == 0) {
        int lastc = fs_writer_copy_file(&w, ADDR_FILE);
        if (lastc >= 0 && lastc != '\n') {
            fs_writer_put(&w, "\r\n", 2);
        } else if (lastc < 0 && lastc != HAL_FS_ENOENT) {
            fs_writer_abort(&w);
            return lastc;
        }
        if (uid_line) {
            char id[RECID_LEN + 1];
            recid_new(id, sizeof(id));
            fs_writer_put(&w, text, (int)(uid_line - text));
            vt_put_raw(&w, "UID", id);
            const char *rest = uid_line + uid_line_len;
            rest += rest < text + len && *rest == '\r';
            rest += rest < text + len && *rest == '\n';
            fs_writer_put(&w, rest, (int)(text + len - rest));
        } else {
            fs_writer_put(&w, text, len);
        }
        if (text[len - 1] != '\n') {
            fs_writer_put(&w, "\r\n", 2);
        }
    }
    int rc = fs_writer_commit(&w);
    if (rc == 0 && had) {
        dbx_appended(IDX_NAME, IDX_TAG, &before, ADDR_FILE); /* the index stays usable */
    }
    return rc;
}

void addr_db_full_name(int rec, char *out, int cap)
{
    char first[48];
    const char *f = addr_db_field(rec, ADDR_FIRST);
    snprintf(first, sizeof(first), "%s", f ? f : ""); /* addr_db_field's may move */
    const char *l = addr_db_field(rec, ADDR_LAST);
    snprintf(out, (size_t)cap, "%s%s%s", first, first[0] && l && l[0] ? " " : "", l ? l : "");
    if (!out[0]) {
        const char *c = addr_db_field(rec, ADDR_COMPANY);
        snprintf(out, (size_t)cap, "%s", c ? c : "");
    }
}
