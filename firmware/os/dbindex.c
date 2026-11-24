#include "os/dbindex.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/crc32.h"

#define MAGIC     "ALMIDX1"
#define EXT_MAGIC 0x31545845u /* "EXT1" */
#define EDGE      4096        /* bytes at each end of the source covered by the stamp */
#define HDR_LEN   (8 + 4 * 6) /* magic, tag, stamp, part count */
#define EXT_LEN   (4 * 6)     /* magic, stamp, CRC */
#define EXT_MAX   16          /* appends recorded before the index must be rebuilt */

static void index_path(char *out, int cap, const char *name)
{
    snprintf(out, (size_t)cap, "%s/%s.idx", DBX_DIR, name);
}

static uint32_t crc_range(int fd, uint32_t off, uint32_t len)
{
    char buf[256];
    uint32_t crc = 0;
    if (hal_fs_seek(fd, off) < 0) {
        return 0;
    }
    while (len > 0) {
        int k = hal_fs_read(fd, buf, len < sizeof(buf) ? (int)len : (int)sizeof(buf));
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
    int rc = hal_fs_stat(src, &e);
    if (rc < 0) {
        return rc;
    }
    out->size = e.size;
    out->mtime = e.mtime;
    int fd = hal_fs_open(src, HAL_FS_READ);
    if (fd < 0) {
        return fd;
    }
    uint32_t edge = e.size < EDGE ? e.size : EDGE;
    out->head = crc_range(fd, 0, edge);
    out->tail = crc_range(fd, e.size - edge, edge);
    hal_fs_close(fd);
    return 0;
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

static bool same_stamp(const dbx_stamp_t *a, const dbx_stamp_t *b)
{
    return a->size == b->size && a->mtime == b->mtime && a->head == b->head && a->tail == b->tail;
}

int dbx_save(const char *name, uint32_t tag, const dbx_stamp_t *st, const dbx_part_t *parts, int n)
{
    if (n < 1 || n > DBX_PARTS_MAX) {
        return HAL_FS_EINVAL;
    }
    char path[HAL_FS_PATH_MAX];
    index_path(path, sizeof(path), name);
    fs_mkdirs(DBX_DIR);
    fs_writer_t w;
    if (fs_writer_open(&w, path) == 0) {
        unsigned char h[HDR_LEN];
        memcpy(h, MAGIC, 8);
        put_le(h + 8, tag);
        put_stamp(h + 12, st);
        put_le(h + 28, (uint32_t)n);
        fs_writer_put(&w, (const char *)h, HDR_LEN);
        uint32_t crc = 0;
        for (int i = 0; i < n; i++) {
            put_u32(&w, parts[i].len);
        }
        for (int i = 0; i < n; i++) {
            fs_writer_put(&w, parts[i].data, (int)parts[i].len);
            crc = crc32_update(crc, parts[i].data, (int)parts[i].len);
        }
        put_u32(&w, crc);
    }
    return fs_writer_commit(&w);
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
    return 0;
}

int dbx_read(dbx_reader_t *r, void *buf, uint32_t len)
{
    if (r->fd < 0 || r->at >= r->n || len != r->lens[r->at]) {
        return HAL_FS_EINVAL;
    }
    int rc = read_all(r->fd, buf, len);
    if (rc < 0) {
        return rc;
    }
    r->crc = crc32_update(r->crc, buf, (int)len);
    r->at++;
    return 0;
}

bool dbx_close(dbx_reader_t *r)
{
    bool ok = false;
    if (r->fd >= 0) {
        unsigned char c[4];
        ok = r->at == r->n && read_all(r->fd, c, 4) == 0 && get_u32(c) == r->crc;
        hal_fs_close(r->fd);
    }
    r->fd = -1;
    return ok;
}

void dbx_appended(const char *name, uint32_t tag, const dbx_stamp_t *before, const char *src)
{
    dbx_stamp_t cur, after;
    uint32_t base, lens[DBX_PARTS_MAX];
    int ext_n, n;
    int fd = read_head(name, tag, &cur, &base, &ext_n, lens, &n);
    if (fd < 0) {
        return;
    }
    hal_fs_close(fd);
    if (!same_stamp(&cur, before) || ext_n >= EXT_MAX || dbx_stamp(src, &after) < 0 ||
        after.size <= before->size) {
        dbx_drop(name); /* it no longer describes the source: rebuilt on the next load */
        return;
    }
    unsigned char x[EXT_LEN];
    put_le(x, EXT_MAGIC);
    put_stamp(x + 4, &after);
    put_le(x + 20, crc32_update(0, x, EXT_LEN - 4));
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
    char path[HAL_FS_PATH_MAX];
    index_path(path, sizeof(path), name);
    hal_fs_remove(path);
}
