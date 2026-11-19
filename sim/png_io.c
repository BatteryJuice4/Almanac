/* png_io.c — PNG read/write via libpng's simplified API. */
#include <png.h>
#include <stdlib.h>
#include <string.h>

#include "sim.h"

bool sim_png_write(const char *path, const uint32_t *rgb, int w, int h)
{
    uint8_t *buf = malloc((size_t)w * h * 3);
    if (!buf) {
        return false;
    }
    for (int i = 0; i < w * h; i++) {
        buf[i * 3 + 0] = (uint8_t)(rgb[i] >> 16);
        buf[i * 3 + 1] = (uint8_t)(rgb[i] >> 8);
        buf[i * 3 + 2] = (uint8_t)rgb[i];
    }
    png_image img;
    memset(&img, 0, sizeof(img));
    img.version = PNG_IMAGE_VERSION;
    img.width = (png_uint_32)w;
    img.height = (png_uint_32)h;
    img.format = PNG_FORMAT_RGB;
    int ok = png_image_write_to_file(&img, path, 0, buf, 0, NULL);
    free(buf);
    return ok != 0;
}

uint32_t *sim_png_read(const char *path, int *w, int *h)
{
    png_image img;
    memset(&img, 0, sizeof(img));
    img.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&img, path)) {
        return NULL;
    }
    img.format = PNG_FORMAT_RGB;
    size_t n = (size_t)img.width * img.height;
    uint8_t *buf = malloc(PNG_IMAGE_SIZE(img));
    uint32_t *out = malloc(n * sizeof(uint32_t));
    if (!buf || !out || !png_image_finish_read(&img, NULL, buf, 0, NULL)) {
        png_image_free(&img);
        free(buf);
        free(out);
        return NULL;
    }
    for (size_t i = 0; i < n; i++) {
        out[i] = ((uint32_t)buf[i * 3] << 16) | ((uint32_t)buf[i * 3 + 1] << 8) | buf[i * 3 + 2];
    }
    free(buf);
    *w = (int)img.width;
    *h = (int)img.height;
    return out;
}
