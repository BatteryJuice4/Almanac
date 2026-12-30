#include "os/dbindex.h"

#include "os/late.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/crc32.h"

#define MAGIC     "ALMIDX1"
#define EXT_MAGIC 0x31545845u /* "EXT1" */
#define EDGE      DBX_EDGE
#define HDR_LEN   (8 + 4 * 6) /* magic, tag, stamp, part count */
#define EXT_LEN   (4 * 6)     /* magic, stamp, CRC */
#define EXT_MAX   16          /* appends recorded before the index must be rebuilt */

static void index_path(char *out, int cap, const char *name)
{
    snprintf(out, (size_t)cap, "%s/%s.idx", DBX_DIR, name);
}

static bool same_stamp(const dbx_stamp_t *a, const dbx_stamp_t *b)
{
    return a->size == b->size && a->mtime == b->mtime && a->head == b->head && a->tail == b->tail;
}

/* ---- Copies in memory ---------------------------------------------------------------------
 * hal_index_cache() holds whole copies of index files, one after another, so an app that
 * is opened again reads its index from PSRAM instead of the card. Each copy has the same
 * stamp rules as the file; when the area is full the oldest copy goes. The area's header
 * and each copy's header carry a CRC (PSRAM loses its contents without power), and the
 * parts' CRC is checked as they are read, as for the file. */
#define MEM_MAGIC 0x314d4449u /* "IDM1" */
#define ENT_MAGIC 0x32544e45u /* "ENT2" */
#define ENT_NAME  16

typedef struct {
    uint32_t magic, used, hcrc, pad;
} mem_head_t;

typedef struct mem_ent {
    uint32_t magic, len; /* len: the whole copy, header included, a multiple of 8 */
    char name[ENT_NAME];
    uint32_t tag;
    dbx_stamp_t st; /* the source it describes (after appends) */
    uint32_t base;  /* the source size the parts cover */
    uint32_t ext_n; /* appends since */
    uint32_t n;
    uint32_t lens[DBX_PARTS_MAX];
    uint32_t crc;  /* of the parts */
    uint32_t hcrc; /* of everything above; 0 while it is being filled */
    uint32_t late; /* not 0: its file is still to be written (dbx_save_later) */
    uint32_t pad;
} mem_ent_t;

/* A copy's file being written a piece at a time (dbx_tick). */
#define TICK_BYTES (8 * 1024)

static struct {
    bool on;
    uint32_t late; /* the copy's number */
    uint32_t off;  /* of its parts, written */
    fs_writer_t w;
} s_wr;
static uint32_t s_late; /* numbers given out */

static uint8_t *s_mem;
static uint32_t s_mem_cap;
static uint8_t *s_scratch; /* the area's last DBX_SCRATCH bytes */
static bool s_mem_checked;
static bool s_lent; /* the area lent to the voice reading aloud (dbx_lend) */

static mem_head_t *mem_head(void)
{
    return (mem_head_t *)(void *)s_mem;
}

static void mem_set_used(uint32_t used)
{
    mem_head()->magic = MEM_MAGIC;
    mem_head()->used = used;
    mem_head()->hcrc = crc32_update(0, mem_head(), 8);
}

static uint32_t ent_hcrc(const mem_ent_t *e)
{
    return crc32_update(0, e, (int)offsetof(mem_ent_t, hcrc)) | 1u; /* never 0 */
}

static bool ent_ok(const mem_ent_t *e)
{
    return e->hcrc != 0 && e->hcrc == ent_hcrc(e);
}

/* The area, checked on first use (anything that does not add up empties it). */
static bool mem_ready(void)
{
    if (s_lent) {
        return false; /* indexes come from the card meanwhile */
    }
    if (s_mem_checked) {
        return s_mem != NULL;
    }
    s_mem_checked = true;
    size_t cap = 0;
    s_mem = hal_index_cache(&cap);
    if (!s_mem || cap < sizeof(mem_head_t) + sizeof(mem_ent_t) || cap > UINT32_MAX) {
        s_mem = NULL;
        return false;
    }
    s_mem_cap = (uint32_t)cap;
    if (s_mem_cap >= 8 * DBX_SCRATCH) {
        s_mem_cap = (s_mem_cap - DBX_SCRATCH) & ~7u;
        s_scratch = s_mem + s_mem_cap;
    }
    mem_head_t *h = mem_head();
    bool ok = h->magic == MEM_MAGIC && h->hcrc == crc32_update(0, h, 8) &&
              h->used >= sizeof(*h) && h->used <= s_mem_cap;
    for (uint32_t off = sizeof(*h); ok && off < h->used;) {
        const mem_ent_t *e = (const mem_ent_t *)(const void *)(s_mem + off);
        ok = h->used - off >= sizeof(*e) && e->magic == ENT_MAGIC && e->len >= sizeof(*e) &&
             e->len % 8 == 0 && e->len <= h->used - off && ent_ok(e);
        off += ok ? e->len : 0;
    }
    if (!ok) {
        mem_set_used(sizeof(mem_head_t));
    }
    return true;
}

static mem_ent_t *mem_find(const char *name)
{
    if (!mem_ready()) {
        return NULL;
    }
    for (uint32_t off = sizeof(mem_head_t); off < mem_head()->used;) {
        mem_ent_t *e = (mem_ent_t *)(void *)(s_mem + off);
        if (ent_ok(e) && !strncmp(e->name, name, ENT_NAME)) {
            return e;
        }
        off += e->len;
    }
    return NULL;
}

static void mem_remove(mem_ent_t *e)
{
    uint32_t off = (uint32_t)((uint8_t *)e - s_mem), len = e->len, used = mem_head()->used;
    memmove(s_mem + off, s_mem + off + len, used - off - len);
    mem_set_used(used - len);
}

static void mem_drop(const char *name)
{
    mem_ent_t *e = mem_find(name);
    if (e) {
        mem_remove(e);
    }
}

static bool write_late(mem_ent_t *e, uint32_t most);

/* Room for a copy of `name` with these parts (its old copy and, if need be, the oldest
 * ones are removed). The copy is not valid until mem_seal(). NULL if it cannot fit. */
static mem_ent_t *mem_reserve(const char *name, uint32_t tag, int n, const uint32_t *lens)
{
    mem_drop(name);
    if (!s_mem || strlen(name) >= ENT_NAME) {
        return NULL;
    }
    uint64_t total = sizeof(mem_ent_t);
    for (int i = 0; i < n; i++) {
        total += lens[i];
    }
    total = (total + 7u) & ~(uint64_t)7u;
    if (total > s_mem_cap - sizeof(mem_head_t)) {
        return NULL;
    }
    while (mem_head()->used + total > s_mem_cap) {
        mem_ent_t *old = (mem_ent_t *)(void *)(s_mem + sizeof(mem_head_t));
        if (ent_ok(old) && old->late) {
            write_late(old, UINT32_MAX); /* its file, while it can still be made */
        }
        mem_remove(old);
    }
    mem_ent_t *e = (mem_ent_t *)(void *)(s_mem + mem_head()->used);
    memset(e, 0, sizeof(*e));
    e->magic = ENT_MAGIC;
    e->len = (uint32_t)total;
    strncpy(e->name, name, ENT_NAME);
    e->tag = tag;
    e->n = (uint32_t)n;
    memcpy(e->lens, lens, (size_t)n * sizeof(lens[0]));
    mem_set_used(mem_head()->used + (uint32_t)total);
    return e;
}

static uint8_t *ent_data(mem_ent_t *e)
{
    return (uint8_t *)(e + 1);
}

static void mem_seal(mem_ent_t *e, const dbx_stamp_t *st, uint32_t base, uint32_t ext_n,
                     uint32_t crc)
{
    e->st = *st;
    e->base = base;
    e->ext_n = ext_n;
    e->crc = crc;
    e->hcrc = ent_hcrc(e);
}

void dbx_forget(void)
{
    dbx_flush();
    if (mem_ready()) {
        mem_set_used(sizeof(mem_head_t));
    }
}

static uint32_t crc_range(int fd, uint32_t off, uint32_t len)
{
    char buf[256];
    uint32_t crc = 0;
    if (late_seek(fd, off) < 0) {
        return 0;
    }
    while (len > 0) {
        int k = late_read(fd, buf, len < sizeof(buf) ? (int)len : (int)sizeof(buf));
        if (k <= 0) {
            break;
        }
        crc = crc32_update(crc, buf, k);
        len -= (uint32_t)k;
    }
    return crc;
}

int dbx_stamp(const char *src, dbx_stamp_t *out)
{
    memset(out, 0, sizeof(*out));
    hal_fs_entry_t e;
    int rc = late_stat(src, &e);
    if (rc < 0) {
        return rc;
    }
    out->size = e.size;
    out->mtime = e.mtime;
    int fd = late_open(src);
    if (fd < 0) {
        return fd;
    }
    uint32_t edge = e.size < EDGE ? e.size : EDGE;
    out->head = crc_range(fd, 0, edge);
    out->tail = crc_range(fd, e.size - edge, edge);
    late_close(fd);
    return 0;
}

void dbx_moved(const dbx_stamp_t *was, const dbx_stamp_t *now)
{
    for (uint32_t off = sizeof(mem_head_t); mem_ready() && off < mem_head()->used;) {
        mem_ent_t *e = (mem_ent_t *)(void *)(s_mem + off);
        if (ent_ok(e) && !memcmp(&e->st, was, sizeof(*was))) {
            e->st = *now;
            if (++s_late == 0) {
                s_late = 1;
            }
            e->late = s_late; /* its file has the old stamp */
            e->hcrc = ent_hcrc(e);
        }
        off += e->len;
    }
}

void *dbx_lend(size_t *size)
{
    *size = 0;
    if (s_lent) {
        return NULL;
    }
    dbx_flush(); /* copies not yet on the card written first */
    size_t cap = 0;
    void *a = hal_index_cache(&cap);
    if (!a || cap < 4096) {
        return NULL;
    }
    s_lent = true;
    s_mem = NULL;
    s_scratch = NULL;
    s_mem_checked = false;
    *size = cap;
    return a;
}

void dbx_unlend(void)
{
    if (s_lent) {
        s_lent = false;
        s_mem_checked = false; /* checked again: what the voice left there does not add up */
        void *a = hal_index_cache(&(size_t){0});
        if (a) {
            memset(a, 0, sizeof(mem_head_t)); /* nor could it by chance */
        }
    }
}

uint8_t *dbx_scratch(void)
{
    return mem_ready() ? s_scratch : NULL;
}

static void put_le(unsigned char *b, uint32_t v)
{
    b[0] = (unsigned char)v;
    b[1] = (unsigned char)(v >> 8);
    b[2] = (unsigned char)(v >> 16);
    b[3] = (unsigned char)(v >> 24);
}

static uint32_t get_u32(const unsigned char *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

static void put_u32(fs_writer_t *w, uint32_t v)
{
    unsigned char b[4];
    put_le(b, v);
    fs_writer_put(w, (const char *)b, 4);
}

static void put_stamp(unsigned char *b, const dbx_stamp_t *st)
{
    put_le(b, st->size);
    put_le(b + 4, st->mtime);
    put_le(b + 8, st->head);
    put_le(b + 12, st->tail);
}

static void get_stamp(const unsigned char *b, dbx_stamp_t *st)
{
    st->size = get_u32(b);
    st->mtime = get_u32(b + 4);
    st->head = get_u32(b + 8);
    st->tail = get_u32(b + 12);
}

/* Everything before the parts. */
static void put_head(fs_writer_t *w, uint32_t tag, const dbx_stamp_t *st, const uint32_t *lens, int n)
{
    unsigned char h[HDR_LEN];
    memcpy(h, MAGIC, 8);
    put_le(h + 8, tag);
    put_stamp(h + 12, st);
    put_le(h + 28, (uint32_t)n);
    fs_writer_put(w, (const char *)h, HDR_LEN);
    for (int i = 0; i < n; i++) {
        put_u32(w, lens[i]);
    }
}

/* One append's record. */
static void ext_rec(unsigned char x[EXT_LEN], const dbx_stamp_t *after)
{
    put_le(x, EXT_MAGIC);
    put_stamp(x + 4, after);
    put_le(x + 20, crc32_update(0, x, EXT_LEN - 4));
}

/* Writes up to `most` bytes of a copy's file (the whole of it: UINT32_MAX). True once it
 * is written, or cannot be. */
static bool write_late(mem_ent_t *e, uint32_t most)
{
    if (s_wr.on && s_wr.late != e->late) {
        fs_writer_abort(&s_wr.w); /* the one it was writing is gone */
        s_wr.on = false;
    }
    if (!s_wr.on) {
        char path[HAL_FS_PATH_MAX];
        index_path(path, sizeof(path), e->name);
        fs_mkdirs(DBX_DIR);
        if (fs_writer_open(&s_wr.w, path) != 0) {
            e->late = 0; /* no card: the database reads its file again next time */
            return true;
        }
        s_wr.on = true;
        s_wr.late = e->late;
        s_wr.off = 0;
        /* With appends, the parts cover less than the source: the header says how much,
         * and one append record what it is now. */
        dbx_stamp_t st = e->st;
        st.size = e->base;
        put_head(&s_wr.w, e->tag, &st, e->lens, (int)e->n);
    }
    uint32_t len = 0;
    for (uint32_t i = 0; i < e->n; i++) {
        len += e->lens[i];
    }
    uint32_t k = len - s_wr.off < most ? len - s_wr.off : most;
    fs_writer_put(&s_wr.w, (const char *)ent_data(e) + s_wr.off, (int)k);
    s_wr.off += k;
    if (s_wr.off < len && !s_wr.w.err) {
        return false;
    }
    put_u32(&s_wr.w, e->crc);
    if (e->ext_n > 0) {
        unsigned char x[EXT_LEN];
        ext_rec(x, &e->st);
        fs_writer_put(&s_wr.w, (const char *)x, EXT_LEN);
    }
    fs_writer_commit(&s_wr.w);
    s_wr.on = false;
    e->late = 0;
    return true;
}

static mem_ent_t *find_late(void)
{
    for (uint32_t off = sizeof(mem_head_t); s_mem && off < mem_head()->used;) {
        mem_ent_t *e = (mem_ent_t *)(void *)(s_mem + off);
        if (ent_ok(e) && e->late) {
            return e;
        }
        off += e->len;
    }
    return NULL;
}

bool dbx_pending(void)
{
    return s_late && mem_ready() && find_late() != NULL;
}

void dbx_tick(void)
{
    mem_ent_t *e = s_late && mem_ready() ? find_late() : NULL;
    if (e) {
        write_late(e, TICK_BYTES);
    } else if (s_wr.on) {
        fs_writer_abort(&s_wr.w);
        s_wr.on = false;
    }
}

void dbx_flush(void)
{
    mem_ent_t *e;
    while (s_late && mem_ready() && (e = find_late()) != NULL) {
        write_late(e, UINT32_MAX);
    }
    if (s_wr.on) {
        fs_writer_abort(&s_wr.w);
        s_wr.on = false;
    }
}

/* A copy in memory of an index just made. False if it does not fit. */
static bool mem_save(const char *name, uint32_t tag, const dbx_stamp_t *st, const dbx_part_t *parts,
                     int n, uint32_t late)
{
    uint32_t lens[DBX_PARTS_MAX] = {0};
    for (int i = 0; i < n; i++) {
        lens[i] = parts[i].len;
    }
    mem_ent_t *e = mem_reserve(name, tag, n, lens);
    if (!e) {
        return false;
    }
    uint8_t *d = ent_data(e);
    uint32_t crc = 0;
    for (int i = 0; i < n; i++) {
        memcpy(d, parts[i].data, parts[i].len);
        crc = crc32_update(crc, d, (int)parts[i].len);
        d += parts[i].len;
    }
    e->late = late;
    mem_seal(e, st, st->size, 0, crc);
    return true;
}

int dbx_save_later(const char *name, uint32_t tag, const dbx_stamp_t *st, const dbx_part_t *parts,
                   int n)
{
    if (n < 1 || n > DBX_PARTS_MAX) {
        return HAL_FS_EINVAL;
    }
    if (++s_late == 0) {
        s_late = 1;
    }
    return mem_save(name, tag, st, parts, n, s_late) ? 0 : dbx_save(name, tag, st, parts, n);
}

int dbx_save(const char *name, uint32_t tag, const dbx_stamp_t *st, const dbx_part_t *parts, int n)
{
    if (n < 1 || n > DBX_PARTS_MAX) {
        return HAL_FS_EINVAL;
    }
    uint32_t lens[DBX_PARTS_MAX];
    for (int i = 0; i < n; i++) {
        lens[i] = parts[i].len;
    }
    char path[HAL_FS_PATH_MAX];
    index_path(path, sizeof(path), name);
    fs_mkdirs(DBX_DIR);
    fs_writer_t w;
    if (fs_writer_open(&w, path) == 0) {
        put_head(&w, tag, st, lens, n);
        uint32_t crc = 0;
        for (int i = 0; i < n; i++) {
            fs_writer_put(&w, parts[i].data, (int)parts[i].len);
            crc = crc32_update(crc, parts[i].data, (int)parts[i].len);
        }
        put_u32(&w, crc);
    }
    int rc = fs_writer_commit(&w);
    if (rc != 0 || !mem_save(name, tag, st, parts, n, 0)) {
        mem_drop(name);
    }
    return rc;
}

static int read_all(int fd, void *buf, uint32_t len)
{
    char *p = buf;
    while (len > 0) {
        int k = hal_fs_read(fd, p, len > 0x7fffffff ? 0x7fffffff : (int)len);
        if (k <= 0) {
            return HAL_FS_EIO;
        }
        p += k;
        len -= (uint32_t)k;
    }
    return 0;
}

/*
 * Reads an index's header and its append records. `cur` gets the stamp of the source the
 * index (with its appends) describes, `base` the size of the source the parts cover,
 * `ext_n` how many appends there are. Returns the open file, positioned at the first
 * part, or HAL_FS_E* if it is not a usable index.
 */
static int read_head(const char *name, uint32_t tag, dbx_stamp_t *cur, uint32_t *base,
                     int *ext_n, uint32_t lens[DBX_PARTS_MAX], int *n_out)
{
    char path[HAL_FS_PATH_MAX];
    index_path(path, sizeof(path), name);
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return fd;
    }
    unsigned char h[HDR_LEN];
    unsigned char lb[4 * DBX_PARTS_MAX];
    uint32_t n = 0;
    if (read_all(fd, h, HDR_LEN) < 0 || memcmp(h, MAGIC, 8) != 0 || get_u32(h + 8) != tag ||
        (n = get_u32(h + 28)) < 1 || n > DBX_PARTS_MAX || read_all(fd, lb, 4 * n) < 0) {
        hal_fs_close(fd);
        return HAL_FS_ENOENT; /* not an index, or another layout */
    }
    get_stamp(h + 12, cur);
    *base = cur->size;
    uint64_t end = HDR_LEN + 4ull * n + 4;
    for (uint32_t i = 0; i < n; i++) {
        lens[i] = get_u32(lb + 4 * i);
        end += lens[i];
    }
    /* Appends recorded after the parts: each a later stamp of the source. */
    *ext_n = 0;
    if (end < UINT32_MAX && hal_fs_seek(fd, (uint32_t)end) == (int32_t)end) {
        unsigned char x[EXT_LEN];
        while (*ext_n < EXT_MAX && read_all(fd, x, EXT_LEN) == 0 && get_u32(x) == EXT_MAGIC &&
               crc32_update(0, x, EXT_LEN - 4) == get_u32(x + 20)) {
            get_stamp(x + 4, cur);
            (*ext_n)++;
        }
    }
    if (hal_fs_seek(fd, HDR_LEN + 4 * n) != (int32_t)(HDR_LEN + 4 * n)) {
        hal_fs_close(fd);
        return HAL_FS_EIO;
    }
    *n_out = (int)n;
    return fd;
}

int dbx_open(dbx_reader_t *r, const char *name, uint32_t tag, const dbx_stamp_t *st)
{
    memset(r, 0, sizeof(*r));
    r->fd = -1;
    /* The copy in memory, while the file is there too (deleting the folder resets it). */
    char path[HAL_FS_PATH_MAX];
    hal_fs_entry_t fe;
    index_path(path, sizeof(path), name);
    mem_ent_t *e = mem_find(name);
    if (!(e && e->late) && hal_fs_stat(path, &fe) < 0) {
        mem_drop(name);
        return HAL_FS_ENOENT;
    }
    if (e && e->tag == tag && same_stamp(&e->st, st) && !(e->ext_n > 0 && e->base == 0)) {
        r->mem = e;
        r->grown_from = e->ext_n > 0 ? e->base : 0;
        r->n = (int)e->n;
        memcpy(r->lens, e->lens, sizeof(r->lens));
        return 0;
    }
    if (e) {
        mem_remove(e); /* out of date */
    }
    dbx_stamp_t cur;
    uint32_t base;
    int ext_n, n;
    int fd = read_head(name, tag, &cur, &base, &ext_n, r->lens, &n);
    if (fd < 0) {
        return fd;
    }
    if (!same_stamp(&cur, st) || (ext_n > 0 && base == 0)) {
        /* The source has changed (or was empty before the appends: then it is simply
         * read, and grown_from keeps meaning "something was appended" when not 0). */
        hal_fs_close(fd);
        return HAL_FS_ENOENT;
    }
    r->grown_from = ext_n > 0 ? base : 0;
    r->n = n;
    r->fd = fd;
    /* Read from the card: keep a copy as it is read. */
    r->fill = mem_reserve(name, tag, n, r->lens);
    r->fill_st = cur;
    r->fill_base = base;
    r->fill_ext = (uint32_t)ext_n;
    return 0;
}

int dbx_read(dbx_reader_t *r, void *buf, uint32_t len)
{
    if ((r->fd < 0 && !r->mem) || r->at >= r->n || len != r->lens[r->at]) {
        return HAL_FS_EINVAL;
    }
    if (r->mem) {
        if (buf) {
            memcpy(buf, ent_data(r->mem) + r->off, len);
        }
        buf = buf ? buf : ent_data(r->mem) + r->off;
    } else if (!buf) {
        if (!r->fill || read_all(r->fd, ent_data(r->fill) + r->off, len) < 0) {
            return HAL_FS_EIO;
        }
        buf = ent_data(r->fill) + r->off;
    } else {
        int rc = read_all(r->fd, buf, len);
        if (rc < 0) {
            return rc;
        }
        if (r->fill) {
            memcpy(ent_data(r->fill) + r->off, buf, len);
        }
    }
    r->off += len;
    r->crc = crc32_update(r->crc, buf, (int)len);
    r->at++;
    return 0;
}

bool dbx_close(dbx_reader_t *r)
{
    bool ok = false;
    if (r->mem) {
        ok = r->at == r->n && r->crc == r->mem->crc;
        if (!ok) {
            mem_remove(r->mem);
        }
    } else if (r->fd >= 0) {
        unsigned char c[4];
        ok = r->at == r->n && read_all(r->fd, c, 4) == 0 && get_u32(c) == r->crc;
        hal_fs_close(r->fd);
        if (r->fill && ok) {
            mem_seal(r->fill, &r->fill_st, r->fill_base, r->fill_ext, r->crc);
        } else if (r->fill) {
            mem_remove(r->fill);
        }
    }
    r->fd = -1;
    r->mem = r->fill = NULL;
    return ok;
}

bool dbx_map(const char *name, uint32_t tag, const dbx_stamp_t *st, const void **parts,
             uint32_t *lens, int n)
{
    dbx_reader_t r;
    if (dbx_open(&r, name, tag, st) < 0) {
        return false;
    }
    bool ok = r.n == n && r.grown_from == 0 && (r.mem || r.fill);
    for (int i = 0; ok && i < n; i++) {
        lens[i] = r.lens[i];
        ok = dbx_read(&r, NULL, r.lens[i]) == 0; /* (checked where it is) */
    }
    ok = dbx_close(&r) && ok;
    mem_ent_t *e = ok ? mem_find(name) : NULL;
    if (!e) {
        return false;
    }
    const uint8_t *d = ent_data(e);
    for (int i = 0; i < n; i++) {
        parts[i] = d;
        d += lens[i];
    }
    return true;
}

void dbx_appended(const char *name, uint32_t tag, const dbx_stamp_t *before, const char *src)
{
    dbx_stamp_t cur, after;
    uint32_t base, lens[DBX_PARTS_MAX];
    int ext_n, n;
    bool grew = dbx_stamp(src, &after) == 0 && after.size > before->size;
    mem_ent_t *e = mem_find(name);
    if (e && grew && e->tag == tag && same_stamp(&e->st, before) && e->ext_n < EXT_MAX) {
        e->st = after;
        e->ext_n++;
        e->hcrc = ent_hcrc(e);
        if (e->late) {
            e->late = ++s_late ? s_late : (s_late = 1); /* its file will say so */
            return;
        }
    } else if (e) {
        mem_remove(e);
    }
    int fd = read_head(name, tag, &cur, &base, &ext_n, lens, &n);
    if (fd < 0) {
        mem_drop(name);
        return;
    }
    hal_fs_close(fd);
    if (!same_stamp(&cur, before) || ext_n >= EXT_MAX || !grew) {
        dbx_drop(name); /* it no longer describes the source: rebuilt on the next load */
        return;
    }
    unsigned char x[EXT_LEN];
    ext_rec(x, &after);
    char path[HAL_FS_PATH_MAX];
    index_path(path, sizeof(path), name);
    fd = hal_fs_open(path, HAL_FS_WRITE | HAL_FS_APPEND);
    bool ok = fd >= 0 && hal_fs_write(fd, x, EXT_LEN) == EXT_LEN;
    if (fd >= 0) {
        ok = hal_fs_close(fd) == 0 && ok;
    }
    if (!ok) {
        dbx_drop(name); /* a cut record would be ignored anyway; be sure */
    }
}

void dbx_drop(const char *name)
{
    mem_drop(name);
    char path[HAL_FS_PATH_MAX];
    index_path(path, sizeof(path), name);
    hal_fs_remove(path);
}
