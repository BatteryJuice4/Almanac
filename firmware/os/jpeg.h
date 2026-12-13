/*
 * jpeg.h — showing JPEG photos (the Photos app): a file on the card decoded by TJpgDec
 * (third_party/tjpgd), fitted into a box with its shape kept, and dithered to black and
 * white. Baseline JPEG only (as cameras write); progressive files are refused.
 * Working memory comes from the app heap and is given back before returning.
 */
#ifndef PDA_OS_JPEG_H
#define PDA_OS_JPEG_H

#include <stdint.h>

enum {
    JPEG_OK = 0,
    JPEG_EOPEN = -1,   /* the file could not be read */
    JPEG_EFORMAT = -2, /* not a JPEG, or damaged */
    JPEG_EKIND = -3,   /* a kind of JPEG we do not decode (progressive, 12-bit...) */
    JPEG_EMEM = -4,
};

/* The picture's size in pixels. */
int jpeg_size(const char *path, int *w, int *h);

/* Decodes path to fit box_w x box_h (never enlarged past 1:1), shades of grey into gray
 * (box_w * box_h bytes, rows of *out_w), and its size into out_w / out_h. */
int jpeg_decode_fit(const char *path, int box_w, int box_h, uint8_t *gray, int *out_w, int *out_h);

/*
 * A grey picture src (sw x sh, rows of sw) at the size dw x dh; of that, the part w x h at
 * (x, y) goes into out (rows of w). Smaller: each pixel is the average of those under it;
 * bigger: the nearest one.
 */
void gray_scale(const uint8_t *src, int sw, int sh, int dw, int dh, int x, int y, int w, int h,
                uint8_t *out);

/* Grey to 1 bit per pixel (Floyd-Steinberg), MSB first, 1 = black, rows of (w + 7) / 8
 * bytes. */
void jpeg_dither(const uint8_t *gray, int w, int h, uint8_t *bits);

/* A message for an error code. */
const char *jpeg_error_text(int rc);

#endif
