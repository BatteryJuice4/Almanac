/* image.c — pictures of either kind (image.h). */
#include "os/image.h"

#include <string.h>

#include "hal.h"
#include "os/png.h"

static int missing_or_bad(const char *path)
{
    hal_fs_entry_t e;
    return hal_fs_stat(path, &e) == 0 && !e.is_dir ? JPEG_EFORMAT : JPEG_EOPEN;
}

int image_kind(const char *path)
{
    uint8_t b[4];
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return IMAGE_NONE;
    }
    int n = hal_fs_read(fd, b, 4);
    hal_fs_close(fd);
    if (n == 4 && b[0] == 0x89 && b[1] == 'P' && b[2] == 'N' && b[3] == 'G') {
        return IMAGE_PNG;
    }
    if (n >= 3 && b[0] == 0xFF && b[1] == 0xD8 && b[2] == 0xFF) {
        return IMAGE_JPEG;
    }
    return IMAGE_NONE;
}

int image_size(const char *path, int *w, int *h)
{
    switch (image_kind(path)) {
    case IMAGE_PNG:
        return png_size(path, w, h);
    case IMAGE_JPEG:
        return jpeg_size(path, w, h);
    default:
        return missing_or_bad(path);
    }
}

int image_decode_fit(const char *path, int box_w, int box_h, uint8_t *gray, int *out_w, int *out_h)
{
    switch (image_kind(path)) {
    case IMAGE_PNG:
        return png_decode_fit(path, box_w, box_h, gray, out_w, out_h);
    case IMAGE_JPEG:
        return jpeg_decode_fit(path, box_w, box_h, gray, out_w, out_h);
    default:
        *out_w = *out_h = 0;
        return missing_or_bad(path);
    }
}

const char *image_error_text(int rc)
{
    switch (rc) {
    case JPEG_OK:
        return "";
    case JPEG_EOPEN:
        return "The picture could not be read.";
    case JPEG_EKIND:
        return "This kind of picture cannot be shown.";
    case JPEG_EMEM:
        return "Not enough memory to show this picture.";
    default:
        return "The picture is damaged, or is not a PNG or JPEG.";
    }
}
