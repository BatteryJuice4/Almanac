/*
 * ean.h — product barcodes (EAN-13, UPC-A, EAN-8) read from a grey picture: our own decoder,
 * from the symbology's public description (ISO/IEC 15420), pure C with no allocation, so the
 * camera module runs it beside quirc and the simulator runs it on its pictures.
 *
 * It reads lines across the picture (rows, then the same rows read right to left), turns each
 * into bars and spaces with a threshold that follows the light along the line, and looks for
 * a code's guard bars; a digit is the nearest of the ten patterns to its four widths. A code
 * counts only when its check digit is right and two lines agree, so a single noisy line never
 * gives a wrong number. UPC-A is EAN-13 with a leading 0 (as shops' systems store it).
 */
#ifndef EAN_H
#define EAN_H

#include <stdint.h>

enum { EAN_NONE = 0, EAN_13 = 13, EAN_8 = 8 };

/* The longest line read, in pixels (wider pictures are read at every other pixel). */
#define EAN_LINE_MAX 1024

/* Reads a code in the picture (w x h, a byte per pixel, 0 black, `stride` bytes a row).
 * Returns EAN_13 or EAN_8 and writes its digits to out (14 bytes: 13 digits and a NUL),
 * or EAN_NONE. */
int ean_find(const uint8_t *grey, int w, int h, int stride, char out[14]);

/* One line of grey values: the code on it, as above (for tests and for a caller's own lines). */
int ean_line(const uint8_t *line, int n, char out[14]);

/* Whether the last digit of `digits` (8 or 13 of them) is their check digit. */
int ean_check_ok(const char *digits, int n);

#endif
