/*
 * jpeg.c — JPEG photos for the screen (jpeg.h): TJpgDec decodes at 1/1..1/8 size, the
 * result is shrunk by averaging to fit, then dithered.
 */
#include "os/jpeg.h"

#include <string.h>

#include "hal.h"
#include "os/os.h"
#include "tjpgd.h"

#define POOL_SIZE 10240 /* TJpgDec's working memory: its input buffer, tables, an MCU */

typedef struct {
    int fd;
    uint8_t *img; /* the decoded picture (dw x dh), or NULL while only reading the size */
    int dw, dh;
} src_t;

static size_t in_fn(JDEC *jd, uint8_t *buf, size_t n)
{
    src_t *s = jd->device;
    if (!buf) { /* skip n bytes */
        uint8_t tmp[64];
        size_t left = n;
        while (left) {
            int k = hal_fs_read(s->fd, tmp, left < sizeof(tmp) ? (int)left : (int)sizeof(tmp));
            if (k <= 0) {
                break;
            }
            left -= (size_t)k;
        }
        return n - left;
    }
    int k = hal_fs_read(s->fd, buf, (int)n);
    return k > 0 ? (size_t)k : 0;
}

static int out_fn(JDEC *jd, void *bitmap, JRECT *r)
{
    src_t *s = jd->device;
    const uint8_t *p = bitmap;
    int w = r->right - r->left + 1;
    for (int y = r->top; y <= r->bottom; y++, p += w) {
        if (y >= s->dh || r->left >= s->dw) {
            continue;
        }
        int n = r->left + w > s->dw ? s->dw - r->left : w;
        memcpy(s->img + (size_t)y * s->dw + r->left, p, (size_t)n);
    }
    return 1;
}

static int result(JRESULT r)
{
    switch (r) {
    case JDR_OK: return JPEG_OK;
    case JDR_INP: return JPEG_EFORMAT; /* the file ended early */
    case JDR_MEM1:
    case JDR_MEM2: return JPEG_EMEM;
    case JDR_FMT2:
    case JDR_FMT3: return JPEG_EKIND;
    default: return JPEG_EFORMAT;
    }
}

/* Opens path and reads the headers. On success the caller closes s->fd. */
static int prepare(const char *path, JDEC *jd, void *pool, src_t *s)
{
    s->fd = hal_fs_open(path, HAL_FS_READ);
    if (s->fd < 0) {
        return JPEG_EOPEN;
    }
    int rc = result(jd_prepare(jd, in_fn, pool, POOL_SIZE, s));
    if (rc == JPEG_OK && (jd->width == 0 || jd->height == 0)) {
        rc = JPEG_EFORMAT;
    }
    if (rc != JPEG_OK) {
        hal_fs_close(s->fd);
    }
    return rc;
}

int jpeg_size(const char *path, int *w, int *h)
{
    size_t mark = os_app_heap_mark();
    void *pool = os_app_alloc(POOL_SIZE);
    JDEC jd;
    src_t s = {0};
    int rc = pool ? prepare(path, &jd, pool, &s) : JPEG_EMEM;
    if (rc == JPEG_OK) {
        *w = jd.width;
        *h = jd.height;
        hal_fs_close(s.fd);
    }
    os_app_heap_release(mark);
    return rc;
}

int jpeg_decode_fit(const char *path, int box_w, int box_h, uint8_t *gray, int *out_w, int *out_h)
{
    *out_w = *out_h = 0;
    if (box_w <= 0 || box_h <= 0) {
        return JPEG_EMEM;
    }
    size_t mark = os_app_heap_mark();
    void *pool = os_app_alloc(POOL_SIZE);
    JDEC jd;
    src_t s = {0};
    int rc = pool ? prepare(path, &jd, pool, &s) : JPEG_EMEM;
    if (rc != JPEG_OK) {
        os_app_heap_release(mark);
        return rc;
    }
    int w = jd.width, h = jd.height;
    /* the fitted size: shape kept, never enlarged */
    int fw = w, fh = h;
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
    /* decode at the smallest of 1/1..1/8 that is still at least the fitted size */
    int sc = 0;
    while (sc < 3 && (w >> (sc + 1)) >= fw && (h >> (sc + 1)) >= fh) {
        sc++;
    }
    s.dw = (w + (1 << sc) - 1) >> sc;
    s.dh = (h + (1 << sc) - 1) >> sc;
    s.img = os_app_alloc((size_t)s.dw * (size_t)s.dh);
    if (!s.img) {
        hal_fs_close(s.fd);
        os_app_heap_release(mark);
        return JPEG_EMEM;
    }
    memset(s.img, 0xFF, (size_t)s.dw * (size_t)s.dh);
    rc = result(jd_decomp(&jd, out_fn, (uint8_t)sc));
    hal_fs_close(s.fd);
    if (rc == JPEG_OK) {
        /* shrink by averaging the source pixels under each output pixel */
        gray_scale(s.img, s.dw, s.dh, fw, fh, 0, 0, fw, fh, gray);
        *out_w = fw;
        *out_h = fh;
    }
    os_app_heap_release(mark);
    return rc;
}

void gray_scale(const uint8_t *src, int sw, int sh, int dw, int dh, int x, int y, int w, int h,
                uint8_t *out)
{
    /* Where output column c starts in the source, c * sw / dw, kept as a whole part and a
     * remainder: no division for each pixel. */
    const int step = sw / dw, step_r = sw % dw;
    const int first = (int)((int64_t)x * sw / dw), first_r = (int)((int64_t)x * sw % dw);
    int was0 = -1, was1 = -1;
    for (int r = 0; r < h; r++, out += w) {
        const int y0 = (int)((int64_t)(y + r) * sh / dh);
        int y1 = (int)((int64_t)(y + r + 1) * sh / dh);
        y1 = y1 > y0 ? y1 : y0 + 1;
        if (y0 == was0 && y1 == was1) { /* enlarged: the same row again */
            memcpy(out, out - w, (size_t)w);
            continue;
        }
        was0 = y0;
        was1 = y1;
        const uint8_t *row = src + (size_t)y0 * (size_t)sw;
        int x0 = first, rem = first_r;
        for (int c = 0; c < w; c++) {
            int x1 = x0 + step;
            rem += step_r;
            if (rem >= dw) {
                rem -= dw;
                x1++;
            }
            const int n = x1 > x0 ? x1 - x0 : 1;
            if (n == 1 && y1 - y0 == 1) {
                out[c] = row[x0];
            } else {
                unsigned sum = 0;
                const uint8_t *p = row + x0;
                for (int k = y0; k < y1; k++, p += sw) {
                    for (int i = 0; i < n; i++) {
                        sum += p[i];
                    }
                }
                out[c] = (uint8_t)(sum / (unsigned)(n * (y1 - y0)));
            }
            x0 = x1;
        }
    }
}

void jpeg_dither(const uint8_t *gray, int w, int h, uint8_t *bits)
{
    const int stride = (w + 7) / 8;
    size_t mark = os_app_heap_mark();
    /* err[x]: 16ths of the errors that the row above left for pixel x */
    int16_t *err = os_app_alloc((size_t)w * sizeof(int16_t));
    if (err) {
        memset(err, 0, (size_t)w * sizeof(int16_t));
    }
    for (int y = 0; y < h; y++, gray += w, bits += stride) {
        unsigned byte = 0;
        int right = 0;       /* for the next pixel */
        int under = 0;       /* for the pixel under this one, so far */
        int under_right = 0; /* and for the one to its right */
        for (int x = 0; x < w; x++) {
            /* without memory: a plain threshold */
            const int v = gray[x] + (err ? (err[x] + right) / 16 : 0);
            const int black = v < 128;
            byte = byte << 1 | (unsigned)black;
            if ((x & 7) == 7) {
                bits[x >> 3] = (uint8_t)byte;
            }
            if (err) {
                const int e = black ? v : v - 255;
                right = e * 7;
                if (x > 0) {
                    err[x - 1] = (int16_t)(under + e * 3);
                }
                under = under_right + e * 5;
                under_right = e;
            }
        }
        if (w & 7) {
            bits[stride - 1] = (uint8_t)(byte << (8 - (w & 7)));
        }
        if (err && w > 0) {
            err[w - 1] = (int16_t)under;
        }
    }
    os_app_heap_release(mark);
}

const char *jpeg_error_text(int rc)
{
    switch (rc) {
    case JPEG_OK: return "";
    case JPEG_EOPEN: return "The photo could not be read from the card.";
    case JPEG_EKIND: return "This kind of JPEG cannot be shown (progressive or unusual).";
    case JPEG_EMEM: return "Not enough memory to show this photo.";
    default: return "The photo is damaged or is not a JPEG.";
    }
}
