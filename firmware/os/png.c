/*
 * png.c — reading PNG pictures (png.h). The chunks are walked in order: IHDR first, then
 * PLTE and tRNS when present, then the IDAT chunks, whose joined contents are one zlib
 * stream; inflate pulls it through read_idat() and pushes the result to take(), which
 * rebuilds each row (its filter undone), turns it to grey, and adds it into the output
 * row it falls in. Chunk CRCs and the zlib checksum are not checked: damage shows as a
 * DEFLATE error or a damaged picture, never as reading out of bounds.
 */
#include "os/png.h"

#include <string.h>

#include "hal.h"
#include "os/inflate.h"
#include "os/os.h"

typedef struct {
    inflate_t z; /* first: the biggest part */
    int fd;
    uint32_t left; /* bytes of the current IDAT chunk still to read */
    bool ended;    /* the IDAT chunks are over */
    /* the picture */
    int w, h, depth, ctype;
    int bpp;      /* bytes a pixel (at least 1), for the filters */
    int rowbytes; /* bytes a row, without its filter byte */
    uint8_t pal[256][3];
    uint8_t alpha[256]; /* a palette entry's opacity (tRNS) */
    bool key;           /* a grey or RGB value that is transparent (tRNS) */
    uint16_t key_v[3];
    bool one;         /* one channel of up to 8 bits: light[] has every value's grey */
    uint8_t light[256];
    /* the row being rebuilt */
    uint8_t *prev, *cur;
    int pos; /* bytes of cur filled, its filter byte first */
    int y;   /* rows done */
    /* the output */
    uint8_t *gray;
    int fw, fh, oy;
    uint32_t *sum, *cnt;
    /* or every row whole, as RGBA (png_decode_rows) */
    png_rgba_fn rows;
    void *rows_ctx;
    uint8_t *rgba;
} png_t;

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static bool read_all(int fd, void *buf, int n)
{
    return hal_fs_read(fd, buf, n) == n;
}

static bool skip(int fd, uint32_t n)
{
    uint8_t tmp[64];
    while (n) {
        int k = n < sizeof(tmp) ? (int)n : (int)sizeof(tmp);
        if (!read_all(fd, tmp, k)) {
            return false;
        }
        n -= (uint32_t)k;
    }
    return true;
}

/* Opens the file and reads the chunks up to the first IDAT (left = its length). */
static int open_png(const char *path, png_t *p)
{
    static const uint8_t SIG[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    p->fd = hal_fs_open(path, HAL_FS_READ);
    if (p->fd < 0) {
        return PNG_EOPEN;
    }
    uint8_t b[13];
    int rc = PNG_EFORMAT;
    if (!read_all(p->fd, b, 8) || memcmp(b, SIG, 8) != 0) {
        goto fail;
    }
    bool have_hdr = false;
    for (;;) {
        if (!read_all(p->fd, b, 8)) {
            goto fail;
        }
        uint32_t len = be32(b);
        const uint8_t *t = b + 4;
        if (len > 0x7FFFFFFF) {
            goto fail;
        }
        if (!memcmp(t, "IHDR", 4)) {
            if (len != 13 || have_hdr || !read_all(p->fd, b, 13)) {
                goto fail;
            }
            uint32_t w = be32(b), h = be32(b + 4);
            p->depth = b[8];
            p->ctype = b[9];
            static const uint8_t CH[7] = {1, 0, 3, 1, 2, 0, 4}; /* channels by colour type */
            int ok_depth;
            switch (p->ctype) {
            case 0:
                ok_depth = 0x1 | 0x2 | 0x4 | 0x8 | 0x10;
                break;
            case 3:
                ok_depth = 0x1 | 0x2 | 0x4 | 0x8;
                break;
            case 2:
            case 4:
            case 6:
                ok_depth = 0x8 | 0x10;
                break;
            default:
                ok_depth = 0;
            }
            if (!w || !h || !(p->depth & ok_depth) || (p->depth & (p->depth - 1)) || b[10] ||
                b[11]) {
                goto fail;
            }
            if (b[12]) {
                rc = PNG_EKIND; /* interlaced */
                goto fail;
            }
            if (w > PNG_MAX_SIDE || h > PNG_MAX_SIDE) {
                rc = PNG_EKIND;
                goto fail;
            }
            p->w = (int)w;
            p->h = (int)h;
            int bits = CH[p->ctype] * p->depth;
            p->bpp = bits < 8 ? 1 : bits / 8;
            p->rowbytes = (int)(((long)w * bits + 7) / 8);
            memset(p->alpha, 255, sizeof(p->alpha));
            have_hdr = true;
            if (!skip(p->fd, 4)) {
                goto fail;
            }
            continue;
        }
        if (!have_hdr) {
            goto fail; /* IHDR must come first */
        }
        if (!memcmp(t, "IDAT", 4)) {
            p->left = len;
            return PNG_OK;
        }
        if (!memcmp(t, "IEND", 4)) {
            goto fail; /* no picture data */
        }
        if (!memcmp(t, "PLTE", 4) && len % 3 == 0 && len <= 768) {
            if (!read_all(p->fd, p->pal, (int)len) || !skip(p->fd, 4)) {
                goto fail;
            }
            continue;
        }
        if (!memcmp(t, "tRNS", 4) && len <= 256) {
            uint8_t v[256];
            if (!read_all(p->fd, v, (int)len) || !skip(p->fd, 4)) {
                goto fail;
            }
            if (p->ctype == 3) {
                memcpy(p->alpha, v, len);
            } else if (p->ctype == 0 && len >= 2) {
                p->key = true;
                p->key_v[0] = (uint16_t)(v[0] << 8 | v[1]);
            } else if (p->ctype == 2 && len >= 6) {
                p->key = true;
                for (int i = 0; i < 3; i++) {
                    p->key_v[i] = (uint16_t)(v[2 * i] << 8 | v[2 * i + 1]);
                }
            }
            continue;
        }
        if (!skip(p->fd, len + 4)) { /* any other chunk, and its CRC */
            goto fail;
        }
    }
fail:
    hal_fs_close(p->fd);
    return rc;
}

/* inflate's input: the IDAT chunks' contents, one after another. */
static int read_idat(void *ctx, uint8_t *buf, int cap)
{
    png_t *p = ctx;
    while (p->left == 0) {
        if (p->ended) {
            return 0;
        }
        uint8_t b[12]; /* the CRC of the chunk just read, then the next one's header */
        if (!read_all(p->fd, b, 12)) {
            return -1;
        }
        if (memcmp(b + 8, "IDAT", 4) != 0) {
            p->ended = true;
            return 0;
        }
        p->left = be32(b + 4);
        if (p->left > 0x7FFFFFFF) {
            return -1;
        }
    }
    int n = cap < (long)p->left ? cap : (int)p->left;
    n = hal_fs_read(p->fd, buf, n);
    if (n <= 0) {
        return -1;
    }
    p->left -= (uint32_t)n;
    return n;
}

static int paeth(int a, int b, int c)
{
    int pa = b - c, pb = a - c, pc = a + b - 2 * c;
    pa = pa < 0 ? -pa : pa;
    pb = pb < 0 ? -pb : pb;
    pc = pc < 0 ? -pc : pc;
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

/* A sample of channel ch of pixel x of the row as 0..255, of 8 or 16 bits; *raw gets its own
 * value (for the transparency key). */
static int sample(const png_t *p, const uint8_t *row, int x, int ch, int nch, uint16_t *raw)
{
    if (p->depth == 16) {
        const uint8_t *q = row + ((size_t)x * nch + ch) * 2;
        *raw = (uint16_t)(q[0] << 8 | q[1]);
        return q[0];
    }
    *raw = row[(size_t)x * nch + ch];
    return *raw;
}

/* A colour as grey, over white paper. */
static inline int grey(int r, int g, int b, int a)
{
    int v = (r * 77 + g * 150 + b * 29) >> 8;
    return a == 255 ? v : (v * a + 255 * (255 - a)) / 255;
}

static void light_init(png_t *p)
{
    p->one = p->depth <= 8 && (p->ctype == 0 || p->ctype == 3);
    for (int i = 0; p->one && i < 1 << p->depth; i++) {
        if (p->ctype == 3) {
            p->light[i] = (uint8_t)grey(p->pal[i][0], p->pal[i][1], p->pal[i][2], p->alpha[i]);
        } else {
            int v = i * 255 / ((1 << p->depth) - 1);
            p->light[i] = (uint8_t)grey(v, v, v, p->key && i == p->key_v[0] ? 0 : 255);
        }
    }
}

/* Row y (filters undone) as RGBA, for png_decode_rows. */
static void row_rgba(png_t *p, const uint8_t *row)
{
    static const uint8_t CH[7] = {1, 0, 3, 1, 2, 0, 4};
    int nch = CH[p->ctype];
    const int d = p->depth, mask = (1 << d) - 1;
    uint8_t *o = p->rgba;
    for (int x = 0; x < p->w; x++, o += 4) {
        uint16_t raw[4];
        int r, g, b, a = 255;
        if (p->ctype == 3) {
            int i = d == 8 ? row[x] : row[x * d >> 3] >> (8 - d - (x * d & 7)) & mask;
            r = p->pal[i][0];
            g = p->pal[i][1];
            b = p->pal[i][2];
            a = p->alpha[i];
        } else if (p->ctype == 0 && d < 8) {
            int i = row[x * d >> 3] >> (8 - d - (x * d & 7)) & mask;
            r = g = b = i * 255 / mask;
            a = p->key && i == p->key_v[0] ? 0 : 255;
        } else if (p->ctype == 4 || p->ctype == 0) {
            r = g = b = sample(p, row, x, 0, nch, raw);
            if (nch == 2) {
                a = sample(p, row, x, 1, nch, raw + 1);
            } else if (p->key && raw[0] == p->key_v[0]) {
                a = 0;
            }
        } else {
            r = sample(p, row, x, 0, nch, raw);
            g = sample(p, row, x, 1, nch, raw + 1);
            b = sample(p, row, x, 2, nch, raw + 2);
            if (nch == 4) {
                a = sample(p, row, x, 3, nch, raw + 3);
            } else if (p->key && raw[0] == p->key_v[0] && raw[1] == p->key_v[1] &&
                       raw[2] == p->key_v[2]) {
                a = 0;
            }
        }
        o[0] = (uint8_t)r;
        o[1] = (uint8_t)g;
        o[2] = (uint8_t)b;
        o[3] = (uint8_t)a;
    }
    p->rows(p->rows_ctx, p->y, p->rgba, p->w);
    p->y++;
}

/* Row y (filters undone) into grey, added into its output row. */
static void row_done(png_t *p, const uint8_t *row)
{
    if (p->rows) {
        row_rgba(p, row);
        return;
    }
    int oy = (int)((long)p->y * p->fh / p->h);
    if (oy != p->oy) { /* the output row before is complete */
        for (int x = 0; x < p->fw; x++) {
            p->gray[(size_t)p->oy * p->fw + x] = (uint8_t)(p->cnt[x] ? p->sum[x] / p->cnt[x] : 255);
            p->sum[x] = p->cnt[x] = 0;
        }
        p->oy = oy;
    }
    static const uint8_t CH[7] = {1, 0, 3, 1, 2, 0, 4};
    int nch = CH[p->ctype];
    const bool plain = p->depth == 8 && (p->ctype == 6 || (p->ctype == 2 && !p->key));
    const int d = p->depth, mask = (1 << d) - 1;
    int ox = 0, part = 0; /* x * fw / w: whole, and its remainder */
    for (int x = 0; x < p->w; x++) {
        int v;
        if (p->one) {
            v = p->light[d == 8 ? row[x] : row[x * d >> 3] >> (8 - d - (x * d & 7)) & mask];
        } else if (plain) {
            const uint8_t *q = row + (size_t)x * (size_t)nch;
            v = grey(q[0], q[1], q[2], nch == 4 ? q[3] : 255);
        } else {
            uint16_t raw[4];
            int r, g, b, a = 255;
            if (p->ctype == 4 || p->ctype == 0) {
                r = g = b = sample(p, row, x, 0, nch, raw);
                if (nch == 2) {
                    a = sample(p, row, x, 1, nch, raw + 1);
                } else if (p->key && raw[0] == p->key_v[0]) {
                    a = 0;
                }
            } else { /* 2 and 6 */
                r = sample(p, row, x, 0, nch, raw);
                g = sample(p, row, x, 1, nch, raw + 1);
                b = sample(p, row, x, 2, nch, raw + 2);
                if (nch == 4) {
                    a = sample(p, row, x, 3, nch, raw + 3);
                } else if (p->key && raw[0] == p->key_v[0] && raw[1] == p->key_v[1] &&
                           raw[2] == p->key_v[2]) {
                    a = 0;
                }
            }
            v = grey(r, g, b, a);
        }
        p->sum[ox] += (uint32_t)v;
        p->cnt[ox]++;
        part += p->fw; /* fw <= w */
        if (part >= p->w) {
            part -= p->w;
            ox++;
        }
    }
    p->y++;
    if (p->y == p->h) { /* the last output row */
        for (int x = 0; x < p->fw; x++) {
            p->gray[(size_t)p->oy * p->fw + x] = (uint8_t)(p->cnt[x] ? p->sum[x] / p->cnt[x] : 255);
        }
    }
}

/* inflate's output: the rows, each a filter byte then rowbytes. */
static int take(void *ctx, const uint8_t *data, int n)
{
    png_t *p = ctx;
    while (n > 0 && p->y < p->h) {
        int some = p->rowbytes + 1 - p->pos;
        some = some < n ? some : n;
        memcpy(p->cur + p->pos, data, (size_t)some);
        p->pos += some;
        data += some;
        n -= some;
        if (p->pos < p->rowbytes + 1) {
            break;
        }
        uint8_t *c = p->cur + 1, *u = p->prev + 1;
        int f = p->cur[0], bpp = p->bpp;
        switch (f) {
        case 0:
            break;
        case 1:
            for (int k = bpp; k < p->rowbytes; k++) {
                c[k] = (uint8_t)(c[k] + c[k - bpp]);
            }
            break;
        case 2:
            for (int k = 0; k < p->rowbytes; k++) {
                c[k] = (uint8_t)(c[k] + u[k]);
            }
            break;
        case 3:
            for (int k = 0; k < p->rowbytes; k++) {
                c[k] = (uint8_t)(c[k] + ((k >= bpp ? c[k - bpp] : 0) + u[k]) / 2);
            }
            break;
        case 4:
            for (int k = 0; k < bpp; k++) {
                c[k] = (uint8_t)(c[k] + u[k]); /* nothing to the left: paeth() picks u */
            }
            for (int k = bpp; k < p->rowbytes; k++) {
                c[k] = (uint8_t)(c[k] + paeth(c[k - bpp], u[k], u[k - bpp]));
            }
            break;
        default:
            return -1; /* not a filter: damaged */
        }
        row_done(p, c);
        uint8_t *t = p->prev;
        p->prev = p->cur;
        p->cur = t;
        p->pos = 0;
    }
    return 0;
}

int png_size(const char *path, int *w, int *h)
{
    size_t mark = os_app_heap_mark();
    png_t *p = os_app_alloc(sizeof(png_t));
    int rc = p ? open_png(path, p) : PNG_EMEM;
    if (rc == PNG_OK) {
        *w = p->w;
        *h = p->h;
        hal_fs_close(p->fd);
    }
    os_app_heap_release(mark);
    return rc;
}

static int run(png_t *p);

int png_decode_fit(const char *path, int box_w, int box_h, uint8_t *gray, int *out_w, int *out_h)
{
    *out_w = *out_h = 0;
    if (box_w <= 0 || box_h <= 0) {
        return PNG_EMEM;
    }
    size_t mark = os_app_heap_mark();
    png_t *p = os_app_alloc(sizeof(png_t));
    if (!p) {
        return PNG_EMEM;
    }
    memset(p, 0, sizeof(*p));
    int rc = open_png(path, p);
    if (rc != PNG_OK) {
        os_app_heap_release(mark);
        return rc;
    }
    int w = p->w, h = p->h, fw = w, fh = h;
    if (fw > box_w || fh > box_h) {
        if ((long)w * box_h > (long)h * box_w) {
            fw = box_w;
            fh = (int)((long)h * box_w / w);
        } else {
            fh = box_h;
            fw = (int)((long)w * box_h / h);
        }
        fw = fw < 1 ? 1 : fw;
        fh = fh < 1 ? 1 : fh;
    }
    light_init(p);
    p->fw = fw;
    p->fh = fh;
    p->gray = gray;
    p->prev = os_app_alloc((size_t)p->rowbytes + 1);
    p->cur = os_app_alloc((size_t)p->rowbytes + 1);
    p->sum = os_app_alloc((size_t)fw * sizeof(uint32_t));
    p->cnt = os_app_alloc((size_t)fw * sizeof(uint32_t));
    if (!p->prev || !p->cur || !p->sum || !p->cnt) {
        hal_fs_close(p->fd);
        os_app_heap_release(mark);
        return PNG_EMEM;
    }
    memset(p->prev, 0, (size_t)p->rowbytes + 1);
    memset(p->sum, 0, (size_t)fw * sizeof(uint32_t));
    memset(p->cnt, 0, (size_t)fw * sizeof(uint32_t));
    memset(gray, 255, (size_t)fw * (size_t)fh);
    rc = run(p);
    hal_fs_close(p->fd);
    if (rc == PNG_OK) {
        *out_w = fw;
        *out_h = fh;
    }
    os_app_heap_release(mark);
    return rc;
}

/* The compressed data, through take(). */
static int run(png_t *p)
{
    int rc;
    /* the zlib header: deflate, no preset dictionary */
    uint8_t zh[2];
    if (read_idat(p, zh, 1) != 1 || read_idat(p, zh + 1, 1) != 1 || (zh[0] & 0x0F) != 8 ||
        (zh[1] & 0x20) || ((zh[0] << 8) | zh[1]) % 31) {
        rc = PNG_EFORMAT;
    } else {
        p->z.read = read_idat;
        p->z.read_ctx = p;
        p->z.write = take;
        p->z.write_ctx = p;
        int zr = inflate_run(&p->z);
        rc = zr == INFLATE_OK && p->y == p->h ? PNG_OK : PNG_EFORMAT;
    }
    return rc;
}

int png_decode_rows(const char *path, png_rgba_fn rows, void *ctx, int *out_w, int *out_h)
{
    size_t mark = os_app_heap_mark();
    png_t *p = os_app_alloc(sizeof(png_t));
    if (!p) {
        return PNG_EMEM;
    }
    memset(p, 0, sizeof(*p));
    int rc = open_png(path, p);
    if (rc != PNG_OK) {
        os_app_heap_release(mark);
        return rc;
    }
    p->rows = rows;
    p->rows_ctx = ctx;
    p->prev = os_app_alloc((size_t)p->rowbytes + 1);
    p->cur = os_app_alloc((size_t)p->rowbytes + 1);
    p->rgba = os_app_alloc((size_t)p->w * 4);
    if (!p->prev || !p->cur || !p->rgba) {
        hal_fs_close(p->fd);
        os_app_heap_release(mark);
        return PNG_EMEM;
    }
    memset(p->prev, 0, (size_t)p->rowbytes + 1);
    if (out_w) {
        *out_w = p->w;
        *out_h = p->h;
    }
    rc = run(p);
    hal_fs_close(p->fd);
    os_app_heap_release(mark);
    return rc;
}
