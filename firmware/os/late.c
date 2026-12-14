/* late.c — see late.h. */
#include "os/late.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/crc32.h"
#include "os/dbindex.h"

#define TAG "late"

#define MAGIC    "ALMNEW1" /* 8 bytes with its NUL */
#define FOOT     48        /* magic, parts, two stamps, CRC */
#define IN_TEXT  0x80000000u
#define LATE_FD  1000 /* handles from here on are ours */
#define HANDLES  4
#define TICK     DBX_SCRATCH

typedef struct {
    uint32_t off; /* IN_TEXT: in the .new file, else in the old file */
    uint32_t len;
} part_t;

/* One file that can have a .new beside it. */
typedef struct {
    const char *path;
    const char *what; /* for late_conflict() */
    bool known;       /* looked at since the start */
    bool on;          /* it has one: */
    bool failed;      /* it could not be put in; not tried again until the next save */
    uint32_t new_size, new_mtime, old_size, old_mtime; /* the files the parts are for */
    dbx_stamp_t was;                                   /* the old file's */
    uint32_t size;                                     /* of the file as it will be */
    int n;
    part_t part[LATE_PARTS];
    int fd_old, fd_new; /* open while anything reads */
    uint32_t at_old, at_new;
} file_t;

static file_t s_file[] = {
    {.path = FS_DATA_DIR "/contacts.vcf", .what = "contacts.vcf", .fd_old = -1, .fd_new = -1},
    {.path = FS_DATA_DIR "/datebook.ics", .what = "datebook.ics", .fd_old = -1, .fd_new = -1},
    {.path = FS_DATA_DIR "/expenses.csv", .what = "expenses.csv", .fd_old = -1, .fd_new = -1},
};
#define FILES ((int)(sizeof(s_file) / sizeof(s_file[0])))

static struct {
    file_t *f; /* NULL: free */
    uint32_t pos;
    int fd; /* a plain file: after its .new was put in while this was open */
} s_h[HANDLES];

/* The save being written. */
static struct {
    file_t *f;
    dbx_stamp_t was;
    uint32_t seen; /* w->total up to which there are parts */
    uint32_t text; /* new text so far */
    int n;
    part_t part[LATE_PARTS];
} s_rec;

/* The file being written from its parts. */
static struct {
    file_t *f;
    int fd;
    uint32_t pos;
} s_put = {.fd = -1};

static bool s_enabled;
static const char *s_conflict;

static void new_path(const file_t *f, char *out, size_t cap)
{
    snprintf(out, cap, "%s.new", f->path);
}

static void tmp_path(const file_t *f, char *out, size_t cap)
{
    snprintf(out, cap, "%s~", f->path);
}

static void put32(unsigned char *b, uint32_t v)
{
    for (int i = 0; i < 4; i++) {
        b[i] = (unsigned char)(v >> (8 * i));
    }
}

static uint32_t get32(const unsigned char *b)
{
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static void put_stamp(unsigned char *b, const dbx_stamp_t *s)
{
    put32(b, s->size);
    put32(b + 4, s->mtime);
    put32(b + 8, s->head);
    put32(b + 12, s->tail);
}

static dbx_stamp_t get_stamp(const unsigned char *b)
{
    return (dbx_stamp_t){get32(b), get32(b + 4), get32(b + 8), get32(b + 12)};
}

static void close_fds(file_t *f)
{
    if (f->fd_old >= 0) {
        hal_fs_close(f->fd_old);
    }
    if (f->fd_new >= 0) {
        hal_fs_close(f->fd_new);
    }
    f->fd_old = f->fd_new = -1;
}

static void stop_putting(void)
{
    if (s_put.f) {
        char tmp[HAL_FS_PATH_MAX];
        tmp_path(s_put.f, tmp, sizeof(tmp));
        hal_fs_close(s_put.fd);
        hal_fs_remove(tmp);
        s_put.f = NULL;
        s_put.fd = -1;
    }
}

/* ---- What is there ---------------------------------------------------------------------- */

/* The stamp of the old file itself, not as it will be. */
static int plain_stamp(file_t *f, dbx_stamp_t *out)
{
    bool on = f->on, known = f->known;
    uint32_t ns = f->new_size;
    f->on = false;
    f->known = true;
    f->new_size = UINT32_MAX; /* (find_file() is told not to look) */
    int rc = dbx_stamp(f->path, out);
    f->on = on;
    f->known = known;
    f->new_size = ns;
    return rc;
}

/* The same file: a card's times are local, so another time zone moves them by whole
 * quarters of an hour. */
static bool same_stamp(const dbx_stamp_t *a, const dbx_stamp_t *b, bool time_too)
{
    uint32_t d = a->mtime > b->mtime ? a->mtime - b->mtime : b->mtime - a->mtime;
    return a->size == b->size && a->head == b->head && a->tail == b->tail &&
           (!time_too || d <= 2 || (d <= 27 * 3600 && (d + 2) % 900 <= 4));
}

/* Reads the .new file's list. 1: good, 0: already in the file, < 0: cannot be put in. */
static int read_list(file_t *f, const char *path, uint32_t size)
{
    unsigned char b[FOOT];
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return -1;
    }
    bool ok = size >= FOOT && hal_fs_seek(fd, size - FOOT) == (int32_t)(size - FOOT) &&
              hal_fs_read(fd, b, FOOT) == FOOT && !memcmp(b, MAGIC, 8);
    uint32_t n = ok ? get32(b + 8) : 0, crc = 0, text = 0;
    ok = ok && n >= 1 && n <= LATE_PARTS && size >= FOOT + 8 * n;
    if (ok) {
        text = size - FOOT - 8 * n;
        ok = hal_fs_seek(fd, text) == (int32_t)text;
    }
    dbx_stamp_t was = get_stamp(b + 12), will = get_stamp(b + 28), now;
    uint64_t total = 0;
    for (uint32_t i = 0; ok && i < n; i++) {
        unsigned char p[8];
        ok = hal_fs_read(fd, p, 8) == 8;
        crc = crc32_update(crc, p, 8);
        f->part[i] = (part_t){get32(p), get32(p + 4)};
        uint32_t off = f->part[i].off & ~IN_TEXT;
        ok = ok && (uint64_t)off + f->part[i].len <= (f->part[i].off & IN_TEXT ? text : was.size);
        total += f->part[i].len;
    }
    hal_fs_close(fd);
    ok = ok && crc32_update(crc, b, FOOT - 4) == get32(b + FOOT - 4) && total == will.size;
    if (!ok || plain_stamp(f, &now) < 0) {
        return -1;
    }
    if (!same_stamp(&now, &was, true)) {
        return same_stamp(&now, &will, false) ? 0 : -1;
    }
    f->n = (int)n;
    f->was = now;
    f->size = will.size;
    return 1;
}

/* Is there a .new file beside f (which may be another card's by now)? */
static bool look(file_t *f)
{
    if (f->known && f->new_size == UINT32_MAX) {
        return false; /* plain_stamp() */
    }
    char path[HAL_FS_PATH_MAX];
    hal_fs_entry_t e, o = {0};
    new_path(f, path, sizeof(path));
    f->known = true;
    if (hal_fs_stat(path, &e) < 0) {
        f->on = false;
        return false;
    }
    bool have = hal_fs_stat(f->path, &o) == 0;
    if (f->on && have && e.size == f->new_size && e.mtime == f->new_mtime && o.size == f->old_size &&
        o.mtime == f->old_mtime) {
        return true;
    }
    close_fds(f);
    if (s_put.f == f) {
        stop_putting();
    }
    f->on = f->failed = false;
    int rc = have ? read_list(f, path, e.size) : -1;
    if (rc == 0) {
        hal_fs_remove(path); /* the power went just after it was put in */
        return false;
    }
    if (rc < 0) {
        char kept[HAL_FS_PATH_MAX];
        snprintf(kept, sizeof(kept), "%s.unsaved", f->path);
        LOG_W(TAG, "%s is not for this %s: kept as %s", path, f->what, kept);
        hal_fs_rename(path, kept);
        s_conflict = f->what;
        return false;
    }
    f->new_size = e.size;
    f->new_mtime = e.mtime;
    f->old_size = o.size;
    f->old_mtime = o.mtime;
    f->on = true;
    return true;
}

static file_t *find_file(const char *path)
{
    for (int i = 0; i < FILES; i++) {
        if (!strcmp(path, s_file[i].path)) {
            return &s_file[i];
        }
    }
    return NULL;
}

void late_enable(bool on)
{
    s_enabled = on;
    s_conflict = NULL;
    s_rec.f = NULL;
    stop_putting();
    for (int i = 0; i < HANDLES; i++) {
        s_h[i].f = NULL;
    }
    for (int i = 0; i < FILES; i++) {
        close_fds(&s_file[i]);
        s_file[i].on = s_file[i].known = s_file[i].failed = false;
    }
}

const char *late_conflict(void)
{
    const char *c = s_conflict;
    s_conflict = NULL;
    return c;
}

/* ---- Reading ---------------------------------------------------------------------------- */

/* len bytes from pos of the file as it will be. The bytes read, or < 0. */
static int read_parts(file_t *f, uint32_t pos, void *buf, int len)
{
    char path[HAL_FS_PATH_MAX];
    uint32_t start = 0;
    int done = 0;
    for (int i = 0; i < f->n && done < len; start += f->part[i].len, i++) {
        const part_t *p = &f->part[i];
        if (pos >= start + p->len) {
            continue;
        }
        bool text = (p->off & IN_TEXT) != 0;
        int *fd = text ? &f->fd_new : &f->fd_old;
        uint32_t *at = text ? &f->at_new : &f->at_old;
        if (*fd < 0) {
            new_path(f, path, sizeof(path));
            *fd = hal_fs_open(text ? path : f->path, HAL_FS_READ);
            *at = 0;
            if (*fd < 0) {
                return *fd;
            }
        }
        uint32_t off = (p->off & ~IN_TEXT) + (pos - start), left = p->len - (pos - start);
        int k = left < (uint32_t)(len - done) ? (int)left : len - done;
        if (*at != off && hal_fs_seek(*fd, off) != (int32_t)off) {
            return HAL_FS_EIO;
        }
        *at = off;
        while (k > 0) {
            int r = hal_fs_read(*fd, (char *)buf + done, k);
            if (r <= 0) {
                return HAL_FS_EIO; /* the list says they are there */
            }
            *at += (uint32_t)r;
            pos += (uint32_t)r;
            done += r;
            k -= r;
        }
    }
    return done;
}

int late_open(const char *path)
{
    file_t *f = find_file(path);
    if (!f || !look(f)) {
        return hal_fs_open(path, HAL_FS_READ);
    }
    for (int i = 0; i < HANDLES; i++) {
        if (!s_h[i].f) {
            s_h[i].f = f;
            s_h[i].pos = 0;
            s_h[i].fd = -1;
            return LATE_FD + i;
        }
    }
    return HAL_FS_EIO;
}

/* Ours, or NULL. One whose file was finished meanwhile goes on in the file itself. */
static int plain_fd(int fd, int *h)
{
    *h = -1;
    if (fd < LATE_FD || fd >= LATE_FD + HANDLES || !s_h[fd - LATE_FD].f) {
        return fd;
    }
    int i = fd - LATE_FD;
    if (s_h[i].f->on) {
        *h = i;
        return -1;
    }
    if (s_h[i].fd < 0) {
        s_h[i].fd = hal_fs_open(s_h[i].f->path, HAL_FS_READ);
        if (s_h[i].fd >= 0) {
            hal_fs_seek(s_h[i].fd, s_h[i].pos);
        }
    }
    return s_h[i].fd;
}

int late_read(int fd, void *buf, int len)
{
    int h;
    fd = plain_fd(fd, &h);
    if (h < 0) {
        return hal_fs_read(fd, buf, len);
    }
    int n = read_parts(s_h[h].f, s_h[h].pos, buf, len);
    s_h[h].pos += n > 0 ? (uint32_t)n : 0;
    return n;
}

int32_t late_seek(int fd, uint32_t off)
{
    int h;
    fd = plain_fd(fd, &h);
    if (h < 0) {
        return hal_fs_seek(fd, off);
    }
    uint32_t size = s_h[h].f->size;
    s_h[h].pos = off < size ? off : size;
    return (int32_t)s_h[h].pos;
}

int late_close(int fd)
{
    if (fd < LATE_FD || fd >= LATE_FD + HANDLES) {
        return hal_fs_close(fd);
    }
    int i = fd - LATE_FD;
    file_t *f = s_h[i].f;
    if (!f) {
        return HAL_FS_EINVAL;
    }
    if (s_h[i].fd >= 0) {
        hal_fs_close(s_h[i].fd);
    }
    s_h[i].f = NULL;
    for (i = 0; i < HANDLES && s_h[i].f != f; i++) {
    }
    if (i == HANDLES && s_put.f != f) {
        close_fds(f);
    }
    return 0;
}

int late_stat(const char *path, hal_fs_entry_t *out)
{
    file_t *f = find_file(path);
    int rc = hal_fs_stat(path, out);
    if (rc == 0 && f && look(f)) {
        out->size = f->size;
        out->mtime = f->new_mtime;
    }
    return rc;
}

/* ---- Saving ----------------------------------------------------------------------------- */

void late_writer_opening(const char *path)
{
    if (s_put.f && !strcmp(path, s_put.f->path)) {
        stop_putting(); /* both write "<path>~" */
    }
}

int late_writer_open(fs_writer_t *w, const char *path)
{
    file_t *f = find_file(path);
    if (!s_enabled || !f || s_rec.f) {
        return fs_writer_open(w, path);
    }
    bool on = look(f);
    hal_fs_entry_t e;
    dbx_stamp_t was = f->was;
    if (hal_fs_stat(path, &e) < 0 || e.size < LATE_MIN || (!on && plain_stamp(f, &was) < 0)) {
        return fs_writer_open(w, path);
    }
    stop_putting();
    char np[HAL_FS_PATH_MAX];
    new_path(f, np, sizeof(np));
    if (fs_writer_open(w, np) < 0) {
        return w->err;
    }
    w->late = true;
    s_rec.f = f;
    s_rec.was = was;
    s_rec.seen = s_rec.text = 0;
    s_rec.n = 0;
    return 0;
}

/* Adds a part, joined to the last one if it goes on there. */
static bool add_part(uint32_t off, uint32_t len)
{
    if (!len) {
        return true;
    }
    part_t *l = s_rec.n ? &s_rec.part[s_rec.n - 1] : NULL;
    if (l && l->off + l->len == off) {
        l->len += len;
        return true;
    }
    if (s_rec.n == LATE_PARTS) {
        return false;
    }
    s_rec.part[s_rec.n++] = (part_t){off, len};
    return true;
}

/* The text put since the last part (all of it in the file by now) becomes one. False, with
 * the bytes that found no place, if there are too many parts or there is too much text. */
static bool text_part(const fs_writer_t *w, uint32_t *rest)
{
    *rest = w->total - s_rec.seen;
    if (!add_part(IN_TEXT | s_rec.text, *rest)) {
        return false;
    }
    s_rec.text += *rest;
    s_rec.seen = w->total;
    *rest = 0;
    return s_rec.text <= LATE_TEXT;
}

/* Too much has changed: from here on w writes the whole file, starting with the parts there
 * are (and `rest`, text written to the .new file that has no part). */
static void write_whole(fs_writer_t *w, uint32_t rest)
{
    file_t *f = s_rec.f;
    char tmp[HAL_FS_PATH_MAX + 1], np[HAL_FS_PATH_MAX + 1], small[256];
    uint8_t *buf = dbx_scratch();
    int cap = buf ? DBX_SCRATCH : (int)sizeof(small);
    buf = buf ? buf : (uint8_t *)small;
    snprintf(np, sizeof(np), "%s~", w->path);
    s_rec.f = NULL;
    w->late = false;
    close_fds(f); /* (a card has few files open at once; they open again when read) */
    if (hal_fs_close(w->fd) < 0 && !w->err) {
        w->err = HAL_FS_EIO;
    }
    w->fd = -1;
    uint32_t total = w->total;
    int text = hal_fs_open(np, HAL_FS_READ), old = hal_fs_open(f->path, HAL_FS_READ);
    int err = w->err ? w->err : text < 0 ? text : old < 0 ? old : 0;
    tmp_path(f, tmp, sizeof(tmp));
    snprintf(w->path, sizeof(w->path), "%s", f->path);
    w->fd = err ? -1 : hal_fs_open(tmp, HAL_FS_WRITE);
    err = !err && w->fd < 0 ? w->fd : err;
    for (int i = 0; i <= s_rec.n && !err; i++) {
        part_t p = i < s_rec.n ? s_rec.part[i] : (part_t){IN_TEXT | s_rec.text, rest};
        int fd = p.off & IN_TEXT ? text : old;
        uint32_t off = p.off & ~IN_TEXT;
        err = p.len && hal_fs_seek(fd, off) != (int32_t)off ? HAL_FS_EIO : 0;
        while (p.len && !err) {
            int k = hal_fs_read(fd, buf, p.len < (uint32_t)cap ? (int)p.len : cap);
            err = k <= 0 ? HAL_FS_EIO : hal_fs_write(w->fd, buf, k) != k ? HAL_FS_ENOSPC : 0;
            p.len -= k > 0 ? (uint32_t)k : 0;
        }
    }
    if (text >= 0) {
        hal_fs_close(text);
    }
    if (old >= 0) {
        hal_fs_close(old);
    }
    hal_fs_remove(np);
    w->err = err;
    w->total = total;
    LOG_I(TAG, "%s: many changes, written whole", f->what);
}

bool late_copy(fs_writer_t *w, int fd, uint32_t off, uint32_t len)
{
    file_t *f = s_rec.f;
    if (!w->late || !f || w->err) {
        return false;
    }
    if (!len) {
        return true;
    }
    uint32_t size = f->on ? f->size : s_rec.was.size, end = off + len;
    if (end > size) {
        w->err = HAL_FS_EIO;
        return true;
    }
    /* What it takes: the parts of the old list it goes over, and their text again. */
    int parts = f->on ? 0 : 1;
    uint32_t text = 0, start = 0;
    for (int i = 0; f->on && i < f->n; start += f->part[i].len, i++) {
        uint32_t a = off > start ? off : start, b = start + f->part[i].len;
        b = b < end ? b : end;
        if (a < b) {
            parts++;
            text += f->part[i].off & IN_TEXT ? b - a : 0;
        }
    }
    uint32_t rest;
    fs_writer_flush(w);
    bool ok = text_part(w, &rest);
    if (!ok || s_rec.n + parts + 1 > LATE_PARTS || s_rec.text + text > LATE_TEXT) {
        write_whole(w, rest);
        return false;
    }
    start = 0;
    for (int i = 0; f->on && i < f->n && !w->err; start += f->part[i].len, i++) {
        uint32_t a = off > start ? off : start, b = start + f->part[i].len;
        b = b < end ? b : end;
        if (a >= b) {
            continue;
        }
        if (!(f->part[i].off & IN_TEXT)) {
            add_part(f->part[i].off + (a - start), b - a);
            w->total += b - a;
            s_rec.seen = w->total;
            continue;
        }
        char buf[128];
        while (a < b && !w->err) {
            int k = b - a < sizeof(buf) ? (int)(b - a) : (int)sizeof(buf);
            if (read_parts(f, a, buf, k) != k) {
                w->err = HAL_FS_EIO;
                break;
            }
            fs_writer_put(w, buf, k);
            a += (uint32_t)k;
        }
        fs_writer_flush(w);
        text_part(w, &rest); /* (there is room: counted above) */
    }
    if (!f->on) {
        add_part(off, len);
        w->total += len;
        s_rec.seen = w->total;
    }
    char last = '\n';
    if (end == size && !w->err && (late_seek(fd, end - 1) < 0 || late_read(fd, &last, 1) != 1)) {
        w->err = HAL_FS_EIO;
    }
    if (last != '\n') {
        fs_writer_put(w, "\r\n", 2); /* as vt_copy() does */
    }
    return true;
}

static uint32_t crc_parts(file_t *f, uint32_t pos, uint32_t len, int *err)
{
    char buf[256];
    uint32_t crc = 0;
    while (len > 0 && !*err) {
        int k = read_parts(f, pos, buf, len < sizeof(buf) ? (int)len : (int)sizeof(buf));
        *err = k <= 0 ? HAL_FS_EIO : 0;
        crc = k > 0 ? crc32_update(crc, buf, k) : crc;
        pos += k > 0 ? (uint32_t)k : 0;
        len -= k > 0 ? (uint32_t)k : 0;
    }
    return crc;
}

void late_writer_finish(fs_writer_t *w)
{
    file_t *f = s_rec.f;
    uint32_t rest;
    if (!w->late || !f) {
        f = find_file(w->path);
        if (f) {
            close_fds(f); /* the file is about to be replaced */
        }
        return;
    }
    if (!w->err && !text_part(w, &rest)) {
        write_whole(w, rest);
        return;
    }
    s_rec.f = NULL;
    close_fds(f);
    f->on = false; /* should this fail, the .new file there was is read again */
    char tmp[HAL_FS_PATH_MAX + 1];
    snprintf(tmp, sizeof(tmp), "%s~", w->path);
    if (w->fd >= 0 && hal_fs_close(w->fd) < 0 && !w->err) {
        w->err = HAL_FS_EIO;
    }
    w->fd = -1;
    if (w->err) {
        return;
    }
    /* Both ends of the file as it will be. */
    memcpy(f->part, s_rec.part, sizeof(f->part));
    f->n = s_rec.n;
    f->was = s_rec.was;
    f->size = w->total;
    f->fd_new = hal_fs_open(tmp, HAL_FS_READ);
    f->at_new = 0;
    uint32_t edge = f->size < DBX_EDGE ? f->size : DBX_EDGE;
    dbx_stamp_t will = {f->size, 0, 0, 0};
    will.head = crc_parts(f, 0, edge, &w->err);
    will.tail = crc_parts(f, f->size - edge, edge, &w->err);
    close_fds(f);
    unsigned char b[FOOT];
    uint32_t crc = 0;
    w->fd = w->err ? -1 : hal_fs_open(tmp, HAL_FS_WRITE | HAL_FS_APPEND);
    if (w->fd < 0) {
        w->err = w->err ? w->err : w->fd;
        return;
    }
    for (int i = 0; i < f->n && !w->err; i++) {
        put32(b, f->part[i].off);
        put32(b + 4, f->part[i].len);
        crc = crc32_update(crc, b, 8);
        w->err = hal_fs_write(w->fd, b, 8) == 8 ? 0 : HAL_FS_ENOSPC;
    }
    memcpy(b, MAGIC, 8);
    put32(b + 8, (uint32_t)f->n);
    put_stamp(b + 12, &f->was);
    put_stamp(b + 28, &will);
    put32(b + 44, crc32_update(crc, b, FOOT - 4));
    if (!w->err && hal_fs_write(w->fd, b, FOOT) != FOOT) {
        w->err = HAL_FS_ENOSPC;
    }
}

void late_writer_done(const fs_writer_t *w)
{
    char path[HAL_FS_PATH_MAX];
    if (!w->late) {
        file_t *f = find_file(w->path);
        if (f) { /* written whole: what its .new file said is in it */
            new_path(f, path, sizeof(path));
            f->on = false;
            if (fs_exists(path)) {
                hal_fs_remove(path);
            }
        }
        return;
    }
    for (int i = 0; i < FILES; i++) {
        file_t *f = &s_file[i];
        hal_fs_entry_t e, o;
        new_path(f, path, sizeof(path));
        if (!strcmp(path, w->path) && hal_fs_stat(path, &e) == 0 && hal_fs_stat(f->path, &o) == 0) {
            f->new_size = e.size;
            f->new_mtime = e.mtime;
            f->old_size = o.size;
            f->old_mtime = o.mtime;
            f->known = f->on = true;
            f->failed = false;
            LOG_I(TAG, "%s: %d parts, %u bytes beside %u", f->what, f->n, (unsigned)e.size,
                  (unsigned)o.size);
        }
    }
}

/* ---- Putting it in ---------------------------------------------------------------------- */

static int put_failed(file_t *f, int err)
{
    LOG_W(TAG, "%s could not be written (%d); its changes stay beside it", f->what, err);
    stop_putting();
    f->failed = true;
    return err;
}

/* Writes up to `most` bytes of the file. 1: more to do, 0: finished, < 0: failed. */
static int put_some(file_t *f, uint32_t most)
{
    char path[HAL_FS_PATH_MAX], tmp[HAL_FS_PATH_MAX], small[256];
    uint8_t *buf = dbx_scratch();
    int cap = buf ? DBX_SCRATCH : (int)sizeof(small);
    buf = buf ? buf : (uint8_t *)small;
    tmp_path(f, tmp, sizeof(tmp));
    if (s_put.f != f) {
        stop_putting();
        int fd = hal_fs_open(tmp, HAL_FS_WRITE);
        if (fd < 0) {
            return put_failed(f, fd);
        }
        s_put.f = f;
        s_put.fd = fd;
        s_put.pos = 0;
    }
    while (s_put.pos < f->size && most > 0) {
        int k = read_parts(f, s_put.pos, buf, most < (uint32_t)cap ? (int)most : cap);
        if (k <= 0 || hal_fs_write(s_put.fd, buf, k) != k) {
            return put_failed(f, k <= 0 ? HAL_FS_EIO : HAL_FS_ENOSPC);
        }
        s_put.pos += (uint32_t)k;
        most -= (uint32_t)k;
    }
    if (s_put.pos < f->size) {
        return 1;
    }
    dbx_stamp_t was, now;
    bool stamp = dbx_stamp(f->path, &was) == 0;
    int rc = hal_fs_close(s_put.fd);
    s_put.f = NULL;
    s_put.fd = -1;
    close_fds(f);
    if (rc >= 0) {
        rc = hal_fs_rename(tmp, f->path);
    }
    if (rc < 0) {
        hal_fs_remove(tmp);
        return put_failed(f, rc);
    }
    new_path(f, path, sizeof(path));
    hal_fs_remove(path); /* (a power cut before this: look() sees that it is in) */
    f->on = false;
    if (stamp && dbx_stamp(f->path, &now) == 0) {
        dbx_moved(&was, &now);
    }
    LOG_I(TAG, "%s written, %u bytes", f->what, (unsigned)f->size);
    return 0;
}

bool late_pending(void)
{
    for (int i = 0; s_enabled && i < FILES; i++) {
        if (!s_file[i].known || (s_file[i].on && !s_file[i].failed)) {
            return true;
        }
    }
    return false;
}

void late_tick(void)
{
    for (int i = 0; i < FILES; i++) {
        file_t *f = &s_file[i];
        if (f->failed && f->on) {
            continue;
        }
        if ((f->on || !f->known) && look(f)) {
            put_some(f, TICK);
            return;
        }
    }
}

int late_settle(const char *path)
{
    int err = 0;
    for (int i = 0; i < FILES; i++) {
        if ((!path || !strcmp(path, s_file[i].path)) && look(&s_file[i])) {
            int rc = put_some(&s_file[i], UINT32_MAX);
            err = rc < 0 ? rc : err;
        }
    }
    return err;
}
