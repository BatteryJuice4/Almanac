#include "os/fs.h"

#include "os/late.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define TAG "fs"

int fs_mkdirs(const char *path)
{
    char p[HAL_FS_PATH_MAX];
    int n = snprintf(p, sizeof(p), "%s", path);
    if (n <= 1 || n >= (int)sizeof(p)) {
        return HAL_FS_EINVAL;
    }
    /* Skip the volume ("/flash"), then create each component. */
    char *s = strchr(p + 1, '/');
    while (s) {
        *s = '\0';
        int rc = hal_fs_mkdir(p);
        *s = '/';
        if (rc < 0 && rc != HAL_FS_EEXIST) {
            return rc;
        }
        s = strchr(s + 1, '/');
    }
    int rc = hal_fs_mkdir(p);
    return rc == HAL_FS_EEXIST ? 0 : rc;
}

bool fs_exists(const char *path)
{
    hal_fs_entry_t e;
    return hal_fs_stat(path, &e) == 0;
}

int fs_read_file(const char *path, char *buf, int cap)
{
    if (cap <= 0) {
        return HAL_FS_EINVAL;
    }
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        buf[0] = '\0';
        return fd;
    }
    int len = 0;
    for (;;) {
        int n = hal_fs_read(fd, buf + len, cap - 1 - len);
        if (n < 0) {
            len = n;
            break;
        }
        len += n;
        if (n == 0) {
            break;
        }
        if (len == cap - 1) {
            char extra;
            if (hal_fs_read(fd, &extra, 1) > 0) {
                buf[len] = '\0';
                hal_fs_close(fd);
                return HAL_FS_ENOSPC;
            }
            break;
        }
    }
    hal_fs_close(fd);
    buf[len < 0 ? 0 : len] = '\0';
    return len;
}

/* ---- Line reader ----------------------------------------------------------------------- */

int fs_reader_open(fs_reader_t *r, const char *path)
{
    r->pos = r->len = 0;
    r->at = 0;
    r->big = NULL;
    r->fd = late_open(path); /* with changes not in the file yet */
    return r->fd < 0 ? r->fd : 0;
}

void fs_reader_use(fs_reader_t *r, char *buf, int cap)
{
    if (buf && cap > (int)sizeof(r->buf)) {
        r->big = buf;
        r->big_cap = cap;
    }
}

uint32_t fs_reader_tell(const fs_reader_t *r)
{
    return r->at - (uint32_t)(r->len - r->pos);
}

bool fs_reader_seek(fs_reader_t *r, uint32_t offset)
{
    int32_t at = r->fd < 0 ? -1 : late_seek(r->fd, offset);
    if (at < 0) {
        return false;
    }
    r->pos = r->len = 0;
    r->at = (uint32_t)at;
    return (uint32_t)at == offset;
}

int fs_reader_line(fs_reader_t *r, char *out, int cap)
{
    char *buf = r->big ? r->big : r->buf;
    int n = 0;
    bool any = false;
    for (;;) {
        if (r->pos == r->len) {
            int got = r->fd < 0 ? -1
                                : late_read(r->fd, buf, r->big ? r->big_cap : (int)sizeof(r->buf));
            if (got <= 0) {
                break;
            }
            r->pos = 0;
            r->len = got;
            r->at += (uint32_t)got;
        }
        any = true;
        const char *from = buf + r->pos;
        int have = r->len - r->pos;
        const char *nl = memchr(from, '\n', (size_t)have);
        int run = nl ? (int)(nl - from) : have;
        int take = run < cap - 1 - n ? run : cap - 1 - n; /* a long line is cut */
        if (take > 0) {
            memcpy(out + n, from, (size_t)take);
            n += take;
        }
        r->pos += run + (nl != NULL);
        if (nl) {
            break;
        }
    }
    if (!any) {
        return -1;
    }
    if (n > 0 && out[n - 1] == '\r') {
        n--;
    }
    out[n] = '\0';
    return n;
}

void fs_reader_close(fs_reader_t *r)
{
    if (r->fd >= 0) {
        late_close(r->fd);
        r->fd = -1;
    }
}

/* ---- Writer ---------------------------------------------------------------------------- */

static void tmp_path(const fs_writer_t *w, char *out, size_t cap)
{
    snprintf(out, cap, "%s~", w->path);
}

int fs_writer_open(fs_writer_t *w, const char *path)
{
    w->n = 0;
    w->total = 0;
    w->err = 0;
    w->fd = -1;
    w->mem = NULL;
    w->late = false;
    late_writer_opening(path);
    if (strlen(path) + 2 > sizeof(w->path)) {
        return w->err = HAL_FS_EINVAL;
    }
    snprintf(w->path, sizeof(w->path), "%s", path);
    char tmp[HAL_FS_PATH_MAX + 1];
    tmp_path(w, tmp, sizeof(tmp));
    w->fd = hal_fs_open(tmp, HAL_FS_WRITE);
    if (w->fd < 0) {
        w->err = w->fd;
        LOG_W(TAG, "cannot write %s (%d)", tmp, w->err);
    }
    return w->err;
}

void fs_writer_flush(fs_writer_t *w)
{
    if (w->mem) {
        if (w->n && !w->err) {
            if (w->mem_len + w->n > w->mem_cap) {
                w->err = HAL_FS_ENOSPC;
            } else {
                memcpy(w->mem + w->mem_len, w->buf, (size_t)w->n);
                w->mem_len += w->n;
            }
        }
        w->n = 0;
        return;
    }
    if (w->n && !w->err) {
        int rc = hal_fs_write(w->fd, w->buf, w->n);
        if (rc != w->n) {
            w->err = rc < 0 ? rc : HAL_FS_ENOSPC;
        }
    }
    w->n = 0;
}

void fs_writer_put(fs_writer_t *w, const char *data, int len)
{
    while (len > 0 && !w->err) {
        if (!w->n && !w->mem && len >= (int)sizeof(w->buf)) {
            /* A long piece goes straight to the file: the card writes many sectors in one
             * command instead of one each. */
            int k = len - len % (int)sizeof(w->buf);
            int rc = hal_fs_write(w->fd, data, k);
            if (rc != k) {
                w->err = rc < 0 ? rc : HAL_FS_ENOSPC;
            }
            w->total += (uint32_t)k;
            data += k;
            len -= k;
            continue;
        }
        int room = (int)sizeof(w->buf) - w->n;
        int k = len < room ? len : room;
        memcpy(w->buf + w->n, data, (size_t)k);
        w->n += k;
        w->total += (uint32_t)k;
        data += k;
        len -= k;
        if (w->n == (int)sizeof(w->buf)) {
            fs_writer_flush(w);
        }
    }
}

void fs_writer_puts(fs_writer_t *w, const char *s)
{
    fs_writer_put(w, s, (int)strlen(s));
}

void fs_writer_printf(fs_writer_t *w, const char *fmt, ...)
{
    char tmp[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n >= (int)sizeof(tmp)) {
        n = (int)sizeof(tmp) - 1; /* callers print short fields only */
    }
    if (n > 0) {
        fs_writer_put(w, tmp, n);
    }
}

void fs_writer_open_mem(fs_writer_t *w, char *out, int cap)
{
    w->n = 0;
    w->total = 0;
    w->err = 0;
    w->fd = -1;
    w->path[0] = '\0';
    w->late = false;
    w->mem = out;
    w->mem_cap = cap;
    w->mem_len = 0;
}

int fs_writer_mem_end(fs_writer_t *w)
{
    fs_writer_flush(w);
    return w->err ? w->err : w->mem_len;
}

int fs_writer_copy_file(fs_writer_t *w, const char *path)
{
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return fd;
    }
    char chunk[256];
    int last = '\n', n;
    while ((n = hal_fs_read(fd, chunk, sizeof(chunk))) > 0) {
        fs_writer_put(w, chunk, n);
        last = (unsigned char)chunk[n - 1];
    }
    hal_fs_close(fd);
    return n < 0 ? n : w->err ? w->err : last;
}

int fs_writer_commit(fs_writer_t *w)
{
    fs_writer_flush(w);
    late_writer_finish(w);
    char tmp[HAL_FS_PATH_MAX + 1];
    tmp_path(w, tmp, sizeof(tmp));
    if (w->fd >= 0) {
        int rc = hal_fs_close(w->fd);
        w->fd = -1;
        if (rc < 0 && !w->err) {
            w->err = rc;
        }
    }
    if (!w->err) {
        int rc = hal_fs_rename(tmp, w->path);
        if (rc < 0) {
            w->err = rc;
        }
    }
    if (w->err) {
        LOG_E(TAG, "saving %s failed (%d); old file kept", w->path, w->err);
        hal_fs_remove(tmp);
    } else {
        late_writer_done(w);
    }
    return w->err;
}

void fs_writer_abort(fs_writer_t *w)
{
    if (w->fd >= 0) {
        hal_fs_close(w->fd);
        w->fd = -1;
        char tmp[HAL_FS_PATH_MAX + 1];
        tmp_path(w, tmp, sizeof(tmp));
        hal_fs_remove(tmp);
    }
}

int fs_write_file(const char *path, const char *data, int len)
{
    fs_writer_t w;
    if (fs_writer_open(&w, path) == 0) {
        fs_writer_put(&w, data, len);
    }
    return fs_writer_commit(&w);
}

bool fs_in_dir(const char *path, const char *dir, char *name, int cap)
{
    size_t n = strlen(dir);
    if (strncmp(path, dir, n) != 0 || path[n] != '/' || !path[n + 1] || strchr(path + n + 1, '/')) {
        return false;
    }
    snprintf(name, (size_t)cap, "%s", path + n + 1);
    return true;
}
