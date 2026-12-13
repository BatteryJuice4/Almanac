#include "apps/sketch/sketch_db.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/crc32.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/os.h"
#include "os/tz.h"
#include "ui/color.h"

#define TAG      "sketch"
#define NAME_MAX 24
#define ROW_B    (SKETCH_W / 2)

typedef struct {
    char name[NAME_MAX];
    char created[32]; /* "YYYY-MM-DD HH:MM" or "" */
    char label[24];
    bool known; /* created and label read from the file (when first shown) */
} entry_t;

/* A whole file: the picture's rows with their filter bytes, and the chunks around them
 * (under 200 bytes). Read and written in one go, which a card does several times faster
 * than in small pieces. */
#define FILE_MAX (SKETCH_H * (ROW_B + 1) + 512)
#define HEAD_MAX 256 /* enough for the creation time, in a file of ours */

static entry_t *s_e;
static uint8_t *s_file; /* FILE_MAX on the app heap */
static int s_n;

static void look(entry_t *e);

static const uint8_t PNG_SIG[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};

bool sketch_db_init(void)
{
    s_n = 0;
    s_e = os_app_alloc(SKETCH_MAX * sizeof(entry_t));
    s_file = os_app_alloc(FILE_MAX);
    return s_e != NULL && s_file != NULL;
}

int sketch_db_count(void)
{
    return s_n;
}

const char *sketch_db_name(int i)
{
    return i >= 0 && i < s_n ? s_e[i].name : "";
}

const char *sketch_db_label(int i)
{
    if (i < 0 || i >= s_n) {
        return "";
    }
    look(&s_e[i]);
    return s_e[i].label;
}

bool sketch_blank(const uint8_t *pix)
{
    /* White, and every byte like the one before it. */
    return pix[0] == (UI_WHITE << 4 | UI_WHITE) && memcmp(pix, pix + 1, SKETCH_BYTES - 1) == 0;
}

static void path_of(const char *name, char *out, int cap)
{
    snprintf(out, (size_t)cap, SKETCH_DIR "/%s", name);
}

static void make_label(entry_t *e)
{
    int y, mo, d, h, mi;
    if (sscanf(e->created, "%d-%d-%d %d:%d", &y, &mo, &d, &h, &mi) == 5) {
        static const char *const mon[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                          "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        char t[12];
        dt_format_time(h, mi, t, sizeof(t));
        snprintf(e->label, sizeof(e->label), "%s %d, %s", mon[(mo - 1) % 12], d, t);
    } else {
        snprintf(e->label, sizeof(e->label), "%s", e->name);
    }
}

/* ---- Reading --------------------------------------------------------------------------- */

typedef struct {
    int fd;
    int cap;    /* bytes of s_file to read at a time */
    int n, pos; /* bytes in s_file, and the next one */
    uint32_t chunk_left; /* IDAT bytes left in the current chunk */
} rd_t;

/* Bytes ready at s_file + pos, reading on when none are left; 0 at the end. */
static int rd_ready(rd_t *r)
{
    if (r->pos == r->n) {
        int n = hal_fs_read(r->fd, s_file, r->cap);
        r->pos = 0;
        r->n = n > 0 ? n : 0;
    }
    return r->n - r->pos;
}

static int rd_byte(rd_t *r)
{
    return rd_ready(r) ? s_file[r->pos++] : -1;
}

static bool rd_bytes(rd_t *r, uint8_t *out, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        int c = rd_byte(r);
        if (c < 0) {
            return false;
        }
        if (out) {
            out[i] = (uint8_t)c;
        }
    }
    return true;
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* Next chunk header: length and type. False at the end or on a read error. */
static bool rd_chunk(rd_t *r, uint32_t *len, char type[5])
{
    uint8_t h[8];
    if (!rd_bytes(r, h, 8)) {
        return false;
    }
    *len = be32(h);
    memcpy(type, h + 4, 4);
    type[4] = '\0';
    return *len < 0x1000000u;
}

/* Moves on to the next IDAT chunk if this one is used up; false at the end. */
static bool idat_more(rd_t *r)
{
    while (r->chunk_left == 0) {
        uint32_t len;
        char type[5];
        if (!rd_bytes(r, NULL, 4) || !rd_chunk(r, &len, type) || strcmp(type, "IDAT") != 0) {
            return false; /* (skipped the previous chunk's CRC) */
        }
        r->chunk_left = len;
    }
    return true;
}

/* One byte of the zlib stream across IDAT chunks; -1 at the end. */
static int idat_byte(rd_t *r)
{
    if (!idat_more(r)) {
        return -1;
    }
    r->chunk_left--;
    return rd_byte(r);
}

/* Up to `most` bytes of the zlib stream that lie together: *p points at them (until the
 * next read). 0 at the end. */
static int idat_run(rd_t *r, int most, const uint8_t **p)
{
    int n = idat_more(r) ? rd_ready(r) : 0;
    n = n > most ? most : n;
    n = (uint32_t)n > r->chunk_left ? (int)r->chunk_left : n;
    *p = s_file + r->pos;
    r->pos += n;
    r->chunk_left -= (uint32_t)n;
    return n;
}

/* Reads the header chunks; stops at the first IDAT (its length in r->chunk_left). */
static int read_head(rd_t *r, uint8_t map[16], char *created, int created_cap)
{
    uint8_t sig[8];
    if (!rd_bytes(r, sig, 8) || memcmp(sig, PNG_SIG, 8) != 0) {
        return SKETCH_E_FORMAT;
    }
    bool ihdr = false;
    for (int i = 0; i < 16; i++) {
        map[i] = UI_WHITE;
    }
    for (;;) {
        uint32_t len;
        char type[5];
        if (!rd_chunk(r, &len, type)) {
            return SKETCH_E_FORMAT;
        }
        if (!strcmp(type, "IDAT")) {
            r->chunk_left = len;
            return ihdr ? 0 : SKETCH_E_FORMAT;
        }
        if (!strcmp(type, "IHDR") && len == 13) {
            uint8_t h[13];
            if (!rd_bytes(r, h, 13) || be32(h) != SKETCH_W || be32(h + 4) != SKETCH_H ||
                h[8] != 4 || h[9] != 3 || h[10] || h[11] || h[12]) {
                return SKETCH_E_FORMAT; /* only our own size and layout */
            }
            ihdr = true;
        } else if (!strcmp(type, "PLTE") && len % 3 == 0 && len <= 48) {
            uint8_t p[48];
            if (!rd_bytes(r, p, len)) {
                return SKETCH_E_FORMAT;
            }
            for (uint32_t k = 0; k < len / 3; k++) { /* nearest panel color */
                map[k] = (uint8_t)((p[3 * k] >= 128) << 2 | (p[3 * k + 1] >= 128) << 1 |
                                   (p[3 * k + 2] >= 128));
            }
        } else if (!strcmp(type, "tEXt") && len < 64) {
            char t[64];
            if (!rd_bytes(r, (uint8_t *)t, len)) {
                return SKETCH_E_FORMAT;
            }
            t[len] = '\0';
            size_t k = strlen(t);
            if (created && !strcmp(t, "Creation Time") && k + 1 < len) {
                snprintf(created, (size_t)created_cap, "%.*s", (int)(len - k - 1), t + k + 1);
            }
        } else if (!rd_bytes(r, NULL, len)) {
            return SKETCH_E_FORMAT;
        }
        if (!rd_bytes(r, NULL, 4)) { /* CRC (not checked: a bad file shows garbage at worst) */
            return SKETCH_E_FORMAT;
        }
    }
}

/* The creation time and the label, read from the file the first time they are wanted: a
 * list of hundreds of sketches opens only the files it shows. */
static void look(entry_t *e)
{
    if (e->known) {
        return;
    }
    e->known = true;
    char path[HAL_FS_PATH_MAX];
    path_of(e->name, path, sizeof(path));
    e->created[0] = '\0';
    rd_t r = {.fd = hal_fs_open(path, HAL_FS_READ), .cap = HEAD_MAX};
    if (r.fd >= 0) {
        uint8_t map[16];
        read_head(&r, map, e->created, sizeof(e->created));
        hal_fs_close(r.fd);
    }
    make_label(e);
}

int sketch_db_read(int i, uint8_t *pix)
{
    if (i < 0 || i >= s_n) {
        return HAL_FS_EINVAL;
    }
    char path[HAL_FS_PATH_MAX];
    path_of(s_e[i].name, path, sizeof(path));
    rd_t rd = {.fd = hal_fs_open(path, HAL_FS_READ), .cap = FILE_MAX}, *r = &rd;
    if (r->fd < 0) {
        return r->fd;
    }
    uint8_t map[16];
    int rc = read_head(r, map, NULL, 0);
    /* zlib header (CM 8, no preset dictionary), then stored blocks only. */
    int cmf = rc ? -1 : idat_byte(r), flg = rc ? -1 : idat_byte(r);
    if (!rc && ((cmf & 0x0f) != 8 || (flg & 0x20) || ((cmf << 8) | flg) % 31)) {
        rc = SKETCH_E_FORMAT;
    }
    int row = 0, col = -1; /* col -1: the row's filter byte next */
    bool final = false;
    while (!rc && !final && row < SKETCH_H) {
        int hdr = idat_byte(r);
        int l0 = idat_byte(r), l1 = idat_byte(r), n0 = idat_byte(r), n1 = idat_byte(r);
        if (hdr < 0 || n1 < 0 || (hdr & 6) != 0 || ((l0 | l1 << 8) ^ (n0 | n1 << 8)) != 0xffff) {
            rc = SKETCH_E_FORMAT; /* compressed (saved by another program) or damaged */
            break;
        }
        final = hdr & 1;
        int left = l0 | l1 << 8;
        while (left > 0 && !rc && row < SKETCH_H) {
            const uint8_t *p;
            int most = col < 0 ? 1 : ROW_B - col;
            int n = idat_run(r, most < left ? most : left, &p);
            left -= n;
            if (n == 0) {
                rc = SKETCH_E_FORMAT;
            } else if (col < 0) {
                rc = *p == 0 ? 0 : SKETCH_E_FORMAT; /* filter "none" only */
                col = 0;
            } else {
                uint8_t *out = pix + row * ROW_B + col;
                for (int k = 0; k < n; k++) {
                    out[k] = (uint8_t)(map[p[k] >> 4] << 4 | map[p[k] & 15]);
                }
                col += n;
                if (col == ROW_B) {
                    col = -1;
                    row++;
                }
            }
        }
    }
    hal_fs_close(r->fd);
    if (!rc && row < SKETCH_H) {
        rc = SKETCH_E_FORMAT;
    }
    if (rc == SKETCH_E_FORMAT) {
        LOG_W(TAG, "%s: not a picture this device can open", s_e[i].name);
    }
    return rc;
}

/* ---- Listing --------------------------------------------------------------------------- */

static int cmp_entry(const void *a, const void *b)
{
    return strcmp(((const entry_t *)a)->name, ((const entry_t *)b)->name);
}

static bool is_png(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && n < NAME_MAX && strcmp(name + n - 4, ".png") == 0;
}

int sketch_db_load(void)
{
    s_n = 0;
    if (!s_e) {
        return 0;
    }
    fs_mkdirs(SKETCH_DIR);
    int dh = hal_fs_dir_open(SKETCH_DIR);
    if (dh < 0) {
        return 0;
    }
    hal_fs_entry_t e;
    while (hal_fs_dir_read(dh, &e) == 1) {
        if (!e.is_dir && is_png(e.name) && s_n < SKETCH_MAX) {
            s_e[s_n].known = false;
            snprintf(s_e[s_n++].name, NAME_MAX, "%.23s", e.name);
        }
    }
    hal_fs_dir_close(dh);
    qsort(s_e, (size_t)s_n, sizeof(s_e[0]), cmp_entry);
    return s_n;
}

/* ---- Writing --------------------------------------------------------------------------- */

typedef struct {
    fs_writer_t *w;
    uint32_t crc;
} chunk_t;

static void put_be32(fs_writer_t *w, uint32_t v)
{
    char b[4] = {(char)(v >> 24), (char)(v >> 16), (char)(v >> 8), (char)v};
    fs_writer_put(w, b, 4);
}

static void chunk_begin(chunk_t *c, fs_writer_t *w, const char *type, uint32_t len)
{
    c->w = w;
    put_be32(w, len);
    fs_writer_put(w, type, 4);
    c->crc = crc32_update(0, type, 4);
}

static void chunk_put(chunk_t *c, const void *data, int len)
{
    fs_writer_put(c->w, data, len);
    c->crc = crc32_update(c->crc, data, len);
}

static void chunk_end(chunk_t *c)
{
    put_be32(c->w, c->crc);
}

static void new_name(char *out, int cap)
{
    long max = 0;
    for (int i = 0; i < s_n; i++) {
        char *end;
        long v = strtol(s_e[i].name, &end, 10);
        if (end != s_e[i].name && !strcmp(end, ".png") && v > max) {
            max = v;
        }
    }
    snprintf(out, (size_t)cap, "%04ld.png", max + 1);
}

static int write_png(const char *path, const uint8_t *pix, const char *created)
{
    fs_writer_t w;
    fs_writer_open_mem(&w, (char *)s_file, FILE_MAX);
    fs_writer_put(&w, (const char *)PNG_SIG, 8);
    chunk_t c;
    uint8_t ihdr[13] = {0, 0, 0, 0, 0, 0, 0, 0, 4, 3, 0, 0, 0}; /* 4-bit palette */
    ihdr[2] = SKETCH_W >> 8;
    ihdr[3] = SKETCH_W & 0xff;
    ihdr[6] = SKETCH_H >> 8;
    ihdr[7] = SKETCH_H & 0xff;
    chunk_begin(&c, &w, "IHDR", 13);
    chunk_put(&c, ihdr, 13);
    chunk_end(&c);
    uint8_t plte[3 * UI_COLOR_COUNT];
    for (int i = 0; i < UI_COLOR_COUNT; i++) {
        uint32_t rgb = ui_color_rgb((ui_color_t)i);
        plte[3 * i] = (uint8_t)(rgb >> 16);
        plte[3 * i + 1] = (uint8_t)(rgb >> 8);
        plte[3 * i + 2] = (uint8_t)rgb;
    }
    chunk_begin(&c, &w, "PLTE", sizeof(plte));
    chunk_put(&c, plte, sizeof(plte));
    chunk_end(&c);
    static const char key[] = "Creation Time";
    chunk_begin(&c, &w, "tEXt", (uint32_t)(sizeof(key) + strlen(created)));
    chunk_put(&c, key, sizeof(key)); /* with its NUL separator */
    chunk_put(&c, created, (int)strlen(created));
    chunk_end(&c);
    /* zlib: header, one stored block (the raw rows fit in 65535), Adler-32. */
    const uint32_t raw = SKETCH_H * (ROW_B + 1);
    chunk_begin(&c, &w, "IDAT", 2 + 5 + raw + 4);
    uint8_t z[7] = {0x78, 0x01, 1, (uint8_t)raw, (uint8_t)(raw >> 8), (uint8_t)~raw,
                    (uint8_t)(~raw >> 8)};
    chunk_put(&c, z, 7);
    uint32_t a = 1, b = 0;
    for (int y = 0; y < SKETCH_H; y++) {
        static const uint8_t filter = 0;
        chunk_put(&c, &filter, 1);
        b += a;
        const uint8_t *row = pix + y * ROW_B;
        chunk_put(&c, row, ROW_B);
        for (int x = 0; x < ROW_B; x++) {
            a += row[x];
            b += a;
        }
        a %= 65521; /* a row adds far too little to overflow either */
        b %= 65521;
    }
    uint8_t ad[4] = {(uint8_t)(b >> 8), (uint8_t)b, (uint8_t)(a >> 8), (uint8_t)a};
    chunk_put(&c, ad, 4);
    chunk_end(&c);
    chunk_begin(&c, &w, "IEND", 0);
    chunk_end(&c);
    int n = fs_writer_mem_end(&w);
    return n < 0 ? n : fs_write_file(path, (const char *)s_file, n);
}

static int index_of(const char *name)
{
    for (int i = 0; i < s_n; i++) {
        if (!strcmp(s_e[i].name, name)) {
            return i;
        }
    }
    return -1;
}

int sketch_db_save(int i, const uint8_t *pix)
{
    if (!s_e) {
        return HAL_FS_EINVAL;
    }
    if (sketch_blank(pix)) {
        if (i >= 0) {
            sketch_db_delete(i);
        }
        return -1;
    }
    entry_t e;
    if (i >= 0 && i < s_n) {
        look(&s_e[i]); /* its creation time is kept */
        e = s_e[i];
    } else {
        if (s_n == SKETCH_MAX) {
            return HAL_FS_ENOSPC;
        }
        memset(&e, 0, sizeof(e));
        e.known = true;
        new_name(e.name, NAME_MAX);
    }
    if (!e.created[0]) {
        dt_t t;
        dt_from_secs(tz_now(), &t);
        snprintf(e.created, sizeof(e.created), "%04d-%02d-%02d %02d:%02d", t.year, t.month,
                 t.day, t.hour, t.min);
    }
    make_label(&e);
    fs_mkdirs(SKETCH_DIR);
    char path[HAL_FS_PATH_MAX];
    path_of(e.name, path, sizeof(path));
    int rc = write_png(path, pix, e.created);
    if (rc < 0) {
        return rc;
    }
    if (i >= 0 && i < s_n) {
        s_e[i] = e;
        return i;
    }
    s_e[s_n++] = e;
    qsort(s_e, (size_t)s_n, sizeof(s_e[0]), cmp_entry);
    return index_of(e.name);
}

int sketch_db_delete(int i)
{
    if (i < 0 || i >= s_n) {
        return HAL_FS_EINVAL;
    }
    char path[HAL_FS_PATH_MAX];
    path_of(s_e[i].name, path, sizeof(path));
    int rc = hal_fs_remove(path);
    if (rc < 0 && rc != HAL_FS_ENOENT) {
        return rc;
    }
    memmove(&s_e[i], &s_e[i + 1], (size_t)(s_n - i - 1) * sizeof(s_e[0]));
    s_n--;
    return 0;
}
