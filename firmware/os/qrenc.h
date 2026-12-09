/*
 * qrenc.h — making QR codes (pda.h revision 23): text into a QR code's modules, our own
 * code from the standard (ISO/IEC 18004). Byte mode only (any bytes; text is UTF-8 or
 * ASCII), versions 1 to 40, the four error-correction levels, the mask chosen by the
 * standard's penalty rules. tests/unit/test_qrenc.c reads its codes back with a decoder.
 */
#ifndef PDA_OS_QRENC_H
#define PDA_OS_QRENC_H

#include <stdbool.h>
#include <stdint.h>

enum { QRENC_L = 0, QRENC_M = 1, QRENC_Q = 2, QRENC_H = 3 }; /* recovers ~7, 15, 25, 30 % */

#define QRENC_MAX_VERSION 40
#define QRENC_MAX_SIZE    177 /* modules a side at version 40 */
/* Bytes for a code's modules (size * size bits, rows of (size + 7) / 8 bytes). */
#define QRENC_BITS_MAX (QRENC_MAX_SIZE * ((QRENC_MAX_SIZE + 7) / 8))
/* Working memory qrenc_make needs (besides the result). */
#define QRENC_WORK_BYTES 8192

/* The most bytes a code of this level can hold (version 40). */
int qrenc_capacity(int level);

/* Makes the smallest code (version from min_version up) holding len bytes at `level`.
 * out: QRENC_BITS_MAX bytes, a module per bit (1 = dark), rows of (size + 7) / 8 bytes,
 * MSB leftmost. work: QRENC_WORK_BYTES. Returns the size in modules (21..177), or 0 if
 * it does not fit. */
int qrenc_make(const uint8_t *data, int len, int level, int min_version, uint8_t *out,
               uint8_t *work);

/* Whether module (x, y) of a code made by qrenc_make is dark. */
static inline bool qrenc_dark(const uint8_t *bits, int size, int x, int y)
{
    return (bits[y * ((size + 7) / 8) + x / 8] >> (7 - x % 8)) & 1;
}

#endif
