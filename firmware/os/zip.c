/*
 * zip.c — ZIP archives (zip.h), from PKWARE's APPNOTE.TXT (sections 4.3.7, 4.3.12, 4.3.16).
 */
#include "os/zip.h"

#include <string.h>

#include "hal.h"
#include "os/crc32.h"

#define EOCD_SIG  0x06054b50u
#define CDIR_SIG  0x02014b50u
#define LOCAL_SIG 0x04034b50u
#define EOCD_MIN  22u
#define EOCD_MAX  (EOCD_MIN + 65535u) /* with the longest comment */

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool read_at(int fd, uint32_t at, void *buf, uint32_t n)
{
    return hal_fs_seek(fd, at) == (int32_t)at && hal_fs_read(fd, buf, (int)n) == (int)n;
}

int zip_open(zip_t *z, const char *path, uint8_t *buf, uint32_t cap)
{
    memset(z, 0, sizeof(*z));
    z->fd = -1;
    hal_fs_entry_t st;
    if (hal_fs_stat(path, &st) != 0)
        return ZIP_EOPEN;
    if (st.size < EOCD_MIN)
        return ZIP_EFORMAT;
    uint32_t tail = st.size < EOCD_MAX ? st.size : EOCD_MAX;
    if (tail > cap)
        return ZIP_EBIG;
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0)
        return ZIP_EOPEN;
    if (!read_at(fd, st.size - tail, buf, tail)) {
        hal_fs_close(fd);
        return ZIP_EOPEN;
    }
    /* the end record, searched from the end (a comment may follow it) */
    int at = -1;
    for (int i = (int)(tail - EOCD_MIN); i >= 0; i--) {
        if (le32(buf + i) == EOCD_SIG && (uint32_t)i + EOCD_MIN + le16(buf + i + 20) <= tail) {
            at = i;
            break;
        }
    }
    if (at < 0) {
        hal_fs_close(fd);
        return ZIP_EFORMAT;
    }
    const uint8_t *e = buf + at;
    uint32_t count = le16(e + 10), size = le32(e + 12), off = le32(e + 16);
    if (count == 0xFFFF || size == 0xFFFFFFFFu || off == 0xFFFFFFFFu ||
        (uint64_t)off + size > st.size) {
        hal_fs_close(fd);
        return ZIP_EFORMAT; /* ZIP64, or nonsense */
    }
    if (size > cap) {
        hal_fs_close(fd);
        return ZIP_EBIG;
    }
    if (!read_at(fd, off, buf, size)) {
        hal_fs_close(fd);
        return ZIP_EOPEN;
    }
    z->fd = fd;
    z->dir = buf;
    z->dir_n = size;
    z->count = count;
    return ZIP_OK;
}

void zip_close(zip_t *z)
{
    if (z->fd >= 0)
        hal_fs_close(z->fd);
    z->fd = -1;
}

bool zip_next(const zip_t *z, uint32_t *pos, zip_entry_t *e)
{
    uint32_t p = *pos;
    if (p + 46 > z->dir_n)
        return false;
    const uint8_t *d = z->dir + p;
    if (le32(d) != CDIR_SIG)
        return false;
    uint32_t nlen = le16(d + 28), xlen = le16(d + 30), clen = le16(d + 32);
    if (p + 46 + nlen + xlen + clen > z->dir_n)
        return false;
    e->flags = le16(d + 8);
    e->method = le16(d + 10);
    e->crc = le32(d + 16);
    e->csize = le32(d + 20);
    e->usize = le32(d + 24);
    e->offset = le32(d + 42);
    e->name = (const char *)d + 46;
    e->name_n = (int)nlen;
    *pos = p + 46 + nlen + xlen + clen;
    return true;
}

bool zip_find(const zip_t *z, const char *name, zip_entry_t *e)
{
    uint32_t pos = 0;
    int n = (int)strlen(name);
    while (zip_next(z, &pos, e))
        if (e->name_n == n && !memcmp(e->name, name, (size_t)n))
            return true;
    return false;
}

typedef struct {
    zip_t *z;
    uint32_t at, left;
    inflate_write_fn write;
    void *ctx;
    uint32_t crc;
} job_t;

static int job_read(void *ctx, uint8_t *buf, int cap)
{
    job_t *j = ctx;
    if (j->left == 0)
        return 0;
    uint32_t n = (uint32_t)cap < j->left ? (uint32_t)cap : j->left;
    if (!read_at(j->z->fd, j->at, buf, n))
        return -1;
    j->at += n;
    j->left -= n;
    return (int)n;
}

static int job_write(void *ctx, const uint8_t *data, int n)
{
    job_t *j = ctx;
    j->crc = crc32_update(j->crc, data, n);
    return j->write(j->ctx, data, n);
}

int zip_extract(zip_t *z, const zip_entry_t *e, inflate_t *work, inflate_write_fn write, void *ctx)
{
    if (e->flags & 1u)
        return ZIP_EMETHOD; /* encrypted */
    if (e->method != 0 && e->method != 8)
        return ZIP_EMETHOD;
    uint8_t h[30];
    if (!read_at(z->fd, e->offset, h, sizeof(h)))
        return ZIP_EOPEN;
    if (le32(h) != LOCAL_SIG)
        return ZIP_EFORMAT;
    job_t j = {z, e->offset + 30u + le16(h + 26) + le16(h + 28), e->csize, write, ctx, 0};
    if (e->method == 0) {
        uint8_t buf[256];
        int n;
        while ((n = job_read(&j, buf, (int)sizeof(buf))) > 0)
            if (job_write(&j, buf, n) < 0)
                return INFLATE_ESTOP;
        if (n < 0)
            return ZIP_EOPEN;
    } else {
        work->read = job_read;
        work->read_ctx = &j;
        work->write = job_write;
        work->write_ctx = &j;
        int rc = inflate_run(work);
        if (rc != INFLATE_OK)
            return rc;
    }
    return j.crc == e->crc ? ZIP_OK : ZIP_ECRC;
}
