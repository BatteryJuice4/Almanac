/*
 * png_write.h — writes an 8-bit indexed PNG, row by row, power-safely (os/fs.h's
 * writer: the file appears only when complete). Uncompressed ("stored") deflate blocks:
 * every PNG reader opens it; the file is a little larger than a compressed one.
 */
#ifndef PDA_OS_PNG_WRITE_H
#define PDA_OS_PNG_WRITE_H

#include <stdint.h>

/* Fills row y (w bytes, palette indexes). */
typedef void (*png_row_fn)(void *ctx, int y, uint8_t *row);

/* palette: n RGB triples (1..256). texts: pairs of keyword and text (tEXt chunks, Latin-1),
 * ntext pairs. Returns 0, or < 0 (HAL_FS_E*). row must hold w bytes. */
int png_write_indexed(const char *path, int w, int h, const uint8_t *palette, int n,
                      const char *const *texts, int ntext, png_row_fn fn, void *ctx, uint8_t *row);

#endif
