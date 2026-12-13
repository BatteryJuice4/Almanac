/* test_sketch.c — Sketch Pad storage (apps/sketch/sketch_db.h): PNG write and read back,
 * numbering, blank sketches, delete, and a compressed PNG from another program. */
#include <stdio.h>
#include <string.h>

#include "apps/sketch/sketch_db.h"
#include "hal.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

extern int64_t g_fake_rtc;
#include "ui/color.h"

/* A 240x200 4-bit palette PNG saved by Pillow (zlib-compressed): one black line. */
static const unsigned char s_pc_png[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,240,0,0,0,200,4,3,0,0,0,36,82,113,97,0,0,0,24,80,76,84,69,0,0,0,0,0,255,0,255,0,0,255,255,255,0,0,255,0,255,255,255,0,255,255,255,46,213,220,119,0,0,0,128,73,68,65,84,120,218,237,218,177,13,0,32,8,69,65,48,238,236,12,110,237,4,20,52,216,220,107,73,184,5,126,158,248,211,10,48,24,12,6,131,193,96,48,24,12,6,131,193,96,48,24,12,6,131,193,96,48,24,12,6,131,193,96,48,24,12,6,131,193,96,48,24,12,6,131,71,219,229,229,182,127,181,230,248,105,188,15,6,131,193,96,48,24,12,6,131,193,96,48,24,12,6,131,193,96,48,24,12,6,131,193,96,48,24,12,6,131,193,96,48,24,12,6,131,193,224,217,30,54,227,3,127,230,173,147,74,0,0,0,0,73,69,78,68,174,66,96,130};

static uint8_t s_a[SKETCH_BYTES], s_b[SKETCH_BYTES];

static void test_roundtrip(void)
{
    CHECK(sketch_db_init());
    CHECK(sketch_db_load() == 0);
    memset(s_a, UI_WHITE << 4 | UI_WHITE, sizeof(s_a));
    CHECK(sketch_blank(s_a));
    CHECK(sketch_db_save(-1, s_a) == -1); /* blank: not kept */
    CHECK(sketch_db_count() == 0);
    for (int i = 0; i < SKETCH_BYTES; i++) {
        s_a[i] = (uint8_t)((i * 7 % 8) << 4 | (i * 3 % 8)); /* every color, both nibbles */
    }
    CHECK(sketch_db_save(-1, s_a) == 0);
    CHECK(!strcmp(sketch_db_name(0), "0001.png"));
    CHECK(sketch_db_save(-1, s_a) == 1);
    CHECK(!strcmp(sketch_db_name(1), "0002.png"));
    CHECK(sketch_db_load() == 2); /* rescan: the time comes back from the tEXt chunk */
    CHECK(strchr(sketch_db_label(0), ',') != NULL);
    memset(s_b, 0, sizeof(s_b));
    CHECK(sketch_db_read(0, s_b) == 0);
    CHECK(!memcmp(s_a, s_b, sizeof(s_a)));
    /* Saving over a sketch keeps its name; a blank one deletes it. */
    s_a[0] = UI_WHITE << 4 | UI_WHITE;
    CHECK(sketch_db_save(0, s_a) == 0);
    CHECK(sketch_db_read(0, s_b) == 0 && !memcmp(s_a, s_b, sizeof(s_a)));
    memset(s_a, UI_WHITE << 4 | UI_WHITE, sizeof(s_a));
    CHECK(sketch_db_save(0, s_a) == -1);
    CHECK(sketch_db_count() == 1 && !strcmp(sketch_db_name(0), "0002.png"));
    CHECK(!fs_exists(SKETCH_DIR "/0001.png"));
    CHECK(sketch_db_delete(0) == 0 && sketch_db_count() == 0);
}

static void test_foreign(void)
{
    CHECK(fs_write_file(SKETCH_DIR "/pc.png", (const char *)s_pc_png, sizeof(s_pc_png)) >= 0);
    CHECK(fs_write_file(SKETCH_DIR "/junk.png", "not a png", 9) >= 0);
    CHECK(sketch_db_load() == 2);
    for (int i = 0; i < 2; i++) {
        CHECK(sketch_db_read(i, s_b) == SKETCH_E_FORMAT);
    }
    CHECK(!strcmp(sketch_db_label(1), "pc.png")); /* no creation time: the file name */
}

/* Names are read from the files when first shown: saving over a sketch whose name was never
 * shown keeps its creation time, and more sketches than one page list in order. */
static void test_lazy(void)
{
    hal_fs_remove(SKETCH_DIR "/pc.png");
    hal_fs_remove(SKETCH_DIR "/junk.png");
    CHECK(sketch_db_load() == 0);
    memset(s_a, UI_BLACK << 4 | UI_WHITE, sizeof(s_a));
    CHECK(sketch_db_save(-1, s_a) == 0 && sketch_db_save(-1, s_a) == 1);
    char before[32];
    snprintf(before, sizeof(before), "%s", sketch_db_label(0));
    CHECK(strchr(before, ',') != NULL);
    g_fake_rtc += 3 * 3600; /* a new creation time would show */
    CHECK(sketch_db_load() == 2);
    s_a[5] = UI_WHITE << 4 | UI_BLACK;
    CHECK(sketch_db_save(0, s_a) == 0);
    CHECK(!strcmp(sketch_db_label(0), before));
    CHECK(sketch_db_load() == 2);
    CHECK(!strcmp(sketch_db_label(0), before));
    CHECK(sketch_db_read(0, s_b) == 0 && !memcmp(s_a, s_b, sizeof(s_a)));
}

/* The file writer passes long pieces straight on, in order with the short ones. */
static void test_long_pieces(void)
{
    static const int len[] = {3, 5000, 256, 1, 255, 256, 700, 10, 2048};
    const char *path = "/sd/pieces.bin";
    fs_writer_t w;
    int at = 0;
    for (int i = 0; i < SKETCH_BYTES; i++) {
        s_a[i] = (uint8_t)(i * 31 + i / 256);
    }
    CHECK(fs_writer_open(&w, path) == 0);
    for (size_t i = 0; i < sizeof(len) / sizeof(len[0]); i++) {
        fs_writer_put(&w, (const char *)s_a + at, len[i]);
        at += len[i];
        CHECK(w.total == (uint32_t)at);
    }
    CHECK(fs_writer_commit(&w) == 0);
    int fd = hal_fs_open(path, HAL_FS_READ);
    CHECK(fd >= 0);
    CHECK(hal_fs_read(fd, s_b, sizeof(s_b)) == at);
    hal_fs_close(fd);
    CHECK(!memcmp(s_a, s_b, (size_t)at));
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_roundtrip();
    test_foreign();
    test_lazy();
    test_long_pieces();
    TEST_MAIN_END();
}
