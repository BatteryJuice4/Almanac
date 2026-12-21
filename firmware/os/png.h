/*
 * png.h — reading PNG pictures for the screen (pda.h revision 24's image view): a file
 * decoded row by row, shrunk to fit a box by averaging, as shades of grey (colour by
 * luminance, transparency over white). Our own code from the PNG specification (W3C,
 * 2nd edition); the compressed data goes through os/inflate.c. Every colour type and bit
 * depth; interlaced (Adam7) files are refused for now. Working memory (about 40 KB plus
 * two rows of the picture) comes from the app heap and is given back before returning.
 */
#ifndef PDA_OS_PNG_H
#define PDA_OS_PNG_H

#include <stdint.h>

/* The same values as jpeg.h's JPEG_* (os/image.h hands either on). */
enum {
    PNG_OK = 0,
    PNG_EOPEN = -1,   /* the file could not be read */
    PNG_EFORMAT = -2, /* not a PNG, or damaged */
    PNG_EKIND = -3,   /* a kind we do not read (interlaced, too wide) */
    PNG_EMEM = -4,
};

#define PNG_MAX_SIDE 8192 /* wider or taller pictures are refused (PNG_EKIND) */

/* The picture's size in pixels (from its header). */
int png_size(const char *path, int *w, int *h);

/* Decodes path to fit box_w x box_h (shape kept, never enlarged), shades of grey into
 * gray (rows of *out_w bytes; box_w * box_h is always enough). */
int png_decode_fit(const char *path, int box_w, int box_h, uint8_t *gray, int *out_w, int *out_h);

/* Decodes path at full size (games' pictures, os/game_img.c): rows(ctx, y, rgba, w) gets each row
 * in turn as w pixels of red, green, blue and opacity, 8 bits each; the size in *out_w, *out_h
 * (may be NULL) before the first row. The rows' memory is the decoder's: copy what is kept. */
typedef void (*png_rgba_fn)(void *ctx, int y, const uint8_t *rgba, int w);
int png_decode_rows(const char *path, png_rgba_fn rows, void *ctx, int *out_w, int *out_h);

#endif
