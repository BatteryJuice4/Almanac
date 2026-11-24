#include "os/dbindex.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/crc32.h"

#define MAGIC   "ALMIDX1"
#define EDGE    4096 /* bytes at each end of the source covered by the stamp */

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

static void put_u32(fs_writer_t *w, uint32_t v)
{
    char b[4] = {(char)v, (char)(v >> 8), (char)(v >> 16), (char)(v >> 24)};
    fs_writer_put(w, b, 4);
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
        fs_writer_put(&w, MAGIC, 8);
        put_u32(&w, tag);
        put_u32(&w, st->size);
        put_u32(&w, st->mtime);
        put_u32(&w, st->head);
        put_u32(&w, st->tail);
        put_u32(&w, (uint32_t)n);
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

static uint32_t get_u32(const unsigned char *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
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

/* Is the source's start, up to `old` bytes, what the index's stamp describes? */
static bool only_grown(const char *src, uint32_t old, uint32_t head, uint32_t tail)
{
    int fd = hal_fs_open(src, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    uint32_t edge = old < EDGE ? old : EDGE;
    bool same = crc_range(fd, 0, edge) == head && crc_range(fd, old - edge, edge) == tail;
    hal_fs_close(fd);
    return same;
}

int dbx_open(dbx_reader_t *r, const char *name, uint32_t tag, const char *src, const dbx_stamp_t *st)
{
    memset(r, 0, sizeof(*r));
    r->fd = -1;
    char path[HAL_FS_PATH_MAX];
    index_path(path, sizeof(path), name);
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return fd;
    }
    unsigned char h[8 + 4 * 6];
    if (read_all(fd, h, sizeof(h)) < 0 || memcmp(h, MAGIC, 8) != 0 || get_u32(h + 8) != tag) {
        hal_fs_close(fd);
        return HAL_FS_ENOENT; /* another layout */
    }
    uint32_t size = get_u32(h + 12);
    if (size != st->size || get_u32(h + 16) != st->mtime || get_u32(h + 20) != st->head ||
        get_u32(h + 24) != st->tail) {
        if (size == 0 || size >= st->size || !only_grown(src, size, get_u32(h + 20), get_u32(h + 24))) {
            hal_fs_close(fd);
            return HAL_FS_ENOENT; /* the source has changed */
        }
        r->grown_from = size;
    }
    uint32_t n = get_u32(h + 28);
    unsigned char lens[4 * DBX_PARTS_MAX];
    if (n < 1 || n > DBX_PARTS_MAX || read_all(fd, lens, 4 * n) < 0) {
        hal_fs_close(fd);
        return HAL_FS_EIO;
    }
    r->n = (int)n;
    for (uint32_t i = 0; i < n; i++) {
        r->lens[i] = get_u32(lens + 4 * i);
    }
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

void dbx_drop(const char *name)
{
    char path[HAL_FS_PATH_MAX];
    index_path(path, sizeof(path), name);
    hal_fs_remove(path);
}
