/*
 * png_write.h — writes an indexed PNG, row by row, power-safely (os/fs.h's writer: the file
 * appears only when complete). 1, 2, 4 or 8 bits a pixel by the palette's size; the rows are
 * compressed by their runs of one byte (a fixed-Huffman deflate block, 2026-12-20: a picture of
 * the screen went from 96 KB to a few KB). The zlib stream is split into IDAT chunks of 512 bytes.
 */
#ifndef PDA_OS_PNG_WRITE_H
#define PDA_OS_PNG_WRITE_H

#include <stdint.h>

/* Fills row y (w bytes, palette indexes). */
typedef void (*png_row_fn)(void *ctx, int y, uint8_t *row);

/* palette: n RGB triples (1..256). texts: pairs of keyword and text (tEXt chunks, Latin-1),
 * ntext pairs. Returns 0, or < 0 (HAL_FS_E*). row must hold w bytes; fn fills it each time (its
 * contents are packed over in between). */
int png_write_indexed(const char *path, int w, int h, const uint8_t *palette, int n,
                      const char *const *texts, int ntext, png_row_fn fn, void *ctx, uint8_t *row);

#endif
