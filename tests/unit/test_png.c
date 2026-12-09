/* test_png.c — os/png.c and os/image.c: pictures of every PNG colour type and bit depth
 * (tools/mkpngvec.py's own encoder: every filter, transparency, IDAT in many chunks,
 * extra chunks) decoded to the grey values worked out by that script, at full size and
 * fitted; a bigger picture shrunk; interlaced, damaged, truncated and missing files
 * refused without crashing; PNG and JPEG told apart. */
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/fs.h"
#include "os/image.h"
#include "os/png.h"
#include "test.h"
#include "test_data.h"

#include "png_vec.h"

#define N(a) ((int)(sizeof(a) / sizeof((a)[0])))

static uint8_t g_file[160 * 1024];
static int g_file_n;
static uint8_t g_gray[320 * 320];

/* A picture from the repository (dir, name) onto the card as /sd/NAME, kept in g_file. */
static void put(const char *dir, const char *name)
{
    char host[512], path[HAL_FS_PATH_MAX];
    snprintf(host, sizeof(host), "%s/%s/%s", PDA_TEST_ROOT, dir, name);
    FILE *f = fopen(host, "rb");
    CHECK(f != NULL);
    if (!f)
        return;
    g_file_n = (int)fread(g_file, 1, sizeof(g_file), f);
    fclose(f);
    snprintf(path, sizeof(path), "/sd/%s", name);
    CHECK_EQ(fs_write_file(path, (const char *)g_file, g_file_n), 0);
}

static void test_vectors(void)
{
    for (int i = 0; i < N(PNGV); i++) {
        const png_vec_t *v = &PNGV[i];
        char name[40], path[64];
        snprintf(name, sizeof(name), "%s.png", v->name);
        snprintf(path, sizeof(path), "/sd/%s", name);
        put("tests/unit/png", name);
        int w = 0, h = 0;
        CHECK_EQ(png_size(path, &w, &h), PNG_OK);
        CHECK(w == v->w && h == v->h);
        int rc = png_decode_fit(path, v->w, v->h, g_gray, &w, &h);
        if (rc != PNG_OK || memcmp(g_gray, v->full, (size_t)(v->w * v->h)) != 0) {
            fprintf(stderr, "%s: rc %d, full size differs\n", v->name, rc);
        }
        CHECK_EQ(rc, PNG_OK);
        CHECK(w == v->w && h == v->h);
        CHECK(memcmp(g_gray, v->full, (size_t)(v->w * v->h)) == 0);
        CHECK_EQ(png_decode_fit(path, 5, 5, g_gray, &w, &h), PNG_OK);
        CHECK(w == v->fw && h == v->fh);
        CHECK(memcmp(g_gray, v->fit, (size_t)(v->fw * v->fh)) == 0);
        CHECK_EQ(image_kind(path), IMAGE_PNG);
    }
    put("tests/unit/png", "big.png");
    int w, h;
    CHECK_EQ(image_size("/sd/big.png", &w, &h), JPEG_OK);
    CHECK(w == BIG_W && h == BIG_H);
    CHECK_EQ(image_decode_fit("/sd/big.png", 64, 64, g_gray, &w, &h), JPEG_OK);
    CHECK(w == BIG_FW && h == BIG_FH);
    CHECK(memcmp(g_gray, big_fit, sizeof(big_fit)) == 0);
    CHECK_EQ(png_decode_fit("/sd/big.png", 400, 400, g_gray, &w, &h), PNG_OK);
    CHECK(w == BIG_W && h == BIG_H); /* never enlarged */
}

static void test_hostile(void)
{
    int w, h;
    CHECK_EQ(png_size("/sd/none.png", &w, &h), PNG_EOPEN);
    CHECK_EQ(image_size("/sd/none.png", &w, &h), JPEG_EOPEN);
    CHECK_EQ(fs_write_file("/sd/text.png", "hello, not a picture", 20), 0);
    CHECK_EQ(image_kind("/sd/text.png"), IMAGE_NONE);
    CHECK_EQ(image_size("/sd/text.png", &w, &h), JPEG_EFORMAT);
    CHECK_EQ(png_size("/sd/text.png", &w, &h), PNG_EFORMAT);

    /* interlaced: the IHDR's last byte (offset 8 + 8 + 12) */
    put("tests/unit/png", "rgb8.png");
    static uint8_t copy[sizeof(g_file)];
    int n = g_file_n;
    memcpy(copy, g_file, (size_t)n);
    copy[28] = 1;
    CHECK_EQ(fs_write_file("/sd/bad.png", (const char *)copy, n), 0);
    CHECK_EQ(png_decode_fit("/sd/bad.png", 50, 50, g_gray, &w, &h), PNG_EKIND);
    /* too wide */
    memcpy(copy, g_file, (size_t)n);
    copy[16] = 0;
    copy[17] = 0;
    copy[18] = 0x40; /* 16384 */
    CHECK_EQ(fs_write_file("/sd/bad.png", (const char *)copy, n), 0);
    CHECK_EQ(png_size("/sd/bad.png", &w, &h), PNG_EKIND);
    /* a colour type and depth that do not go together */
    memcpy(copy, g_file, (size_t)n);
    copy[24] = 4;
    CHECK_EQ(fs_write_file("/sd/bad.png", (const char *)copy, n), 0);
    CHECK_EQ(png_size("/sd/bad.png", &w, &h), PNG_EFORMAT);

    /* every truncation of a picture, and every byte changed in turn: an answer, no crash */
    put("tests/unit/png", "pal4.png");
    n = g_file_n;
    for (int cut = 0; cut < n; cut++) {
        CHECK_EQ(fs_write_file("/sd/cut.png", (const char *)g_file, cut), 0);
        int rc = png_decode_fit("/sd/cut.png", 13, 7, g_gray, &w, &h);
        CHECK(rc == PNG_EFORMAT || rc == PNG_EOPEN || rc == PNG_OK);
        if (rc == PNG_OK) { /* cut after the picture data (the checksum, IEND): it is whole */
            CHECK(memcmp(g_gray, pal4_full, sizeof(pal4_full)) == 0);
        }
    }
    for (int i = 8; i < n; i++) {
        memcpy(copy, g_file, (size_t)n);
        copy[i] ^= 0x5A;
        CHECK_EQ(fs_write_file("/sd/flip.png", (const char *)copy, n), 0);
        int rc = png_decode_fit("/sd/flip.png", 13, 7, g_gray, &w, &h);
        CHECK(rc <= 0 && rc >= PNG_EMEM);
        if (rc == PNG_OK) {
            CHECK(w >= 1 && h >= 1 && w <= 13 && h <= 7);
        }
    }

    /* a JPEG is told apart and handed to the JPEG decoder */
    put("tests/ui/camera", "still_life.jpg");
    CHECK_EQ(image_kind("/sd/still_life.jpg"), IMAGE_JPEG);
    CHECK(image_size("/sd/still_life.jpg", &w, &h) == JPEG_OK && w == 640 && h == 480);
    CHECK_EQ(image_decode_fit("/sd/still_life.jpg", 64, 64, g_gray, &w, &h), JPEG_OK);
    CHECK(w == 64 && h == 48);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_vectors();
    test_hostile();
    TEST_MAIN_END();
}
