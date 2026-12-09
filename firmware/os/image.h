/*
 * image.h — pictures from files, whatever their kind (pda.h revision 24's image view):
 * PNG (os/png.h) or baseline JPEG (os/jpeg.h), told apart by their first bytes, decoded
 * to shades of grey fitted into a box.
 */
#ifndef PDA_OS_IMAGE_H
#define PDA_OS_IMAGE_H

#include <stdint.h>

#include "os/jpeg.h" /* the error codes: JPEG_OK, JPEG_EOPEN, ... (png.h's are the same) */

enum { IMAGE_NONE = 0, IMAGE_PNG = 1, IMAGE_JPEG = 2 };

/* What kind of picture the file holds (IMAGE_NONE: neither, or unreadable). */
int image_kind(const char *path);
/* As jpeg_size / jpeg_decode_fit, for either kind. JPEG_EFORMAT for anything else. */
int image_size(const char *path, int *w, int *h);
int image_decode_fit(const char *path, int box_w, int box_h, uint8_t *gray, int *out_w, int *out_h);
/* A message for an error code (for any kind). */
const char *image_error_text(int rc);

#endif
