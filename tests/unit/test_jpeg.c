/* test_jpeg.c — photos for the screen (os/jpeg.c with TJpgDec): sizes, fitting with the
 * shape kept, never enlarging, dithering, a progressive JPEG and damaged files refused
 * (truncated at every length tried, and bytes changed) without crashing. Also the
 * expense row a scanned code carries (exp_db_parse_row). */
#include <stdio.h>
#include <string.h>

#include "apps/expense/expense_db.h"
#include "hal.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/jpeg.h"
#include "test.h"
#include "test_data.h"

static char g_file[64 * 1024];
static int g_file_n;

/* A test picture from tests/ui/camera into g_file and onto the card as /sd/NAME. */
static void put(const char *name)
{
    char host[512], path[HAL_FS_PATH_MAX];
    snprintf(host, sizeof(host), "%s/tests/ui/camera/%s", PDA_TEST_ROOT, name);
    FILE *f = fopen(host, "rb");
    CHECK(f != NULL);
    if (!f)
        return;
    g_file_n = (int)fread(g_file, 1, sizeof(g_file), f);
    fclose(f);
    snprintf(path, sizeof(path), "/sd/%s", name);
    CHECK_EQ(fs_write_file(path, g_file, g_file_n), 0);
}

static void test_decode(void)
{
    static uint8_t gray[240 * 240], bits[30 * 240];
    int w, h;
    put("still_life.jpg");
    CHECK(jpeg_size("/sd/still_life.jpg", &w, &h) == JPEG_OK && w == 640 && h == 480);
    CHECK_EQ(jpeg_decode_fit("/sd/still_life.jpg", 240, 202, gray, &w, &h), JPEG_OK);
    CHECK(w == 240 && h == 180); /* 4:3 kept, fitted to the width */
    long sum = 0;
    for (int i = 0; i < w * h; i++)
        sum += gray[i];
    int mean = (int)(sum / (w * h));
    CHECK(mean > 60 && mean < 200); /* a picture, not blank or black */
    jpeg_dither(gray, w, h, bits);
    int black = 0;
    for (int i = 0; i < 30 * h; i++)
        for (int b = 0; b < 8; b++)
            black += (bits[i] >> b) & 1;
    /* about as much black as the picture was dark */
    int want = (255 - mean) * w * h / 255;
    CHECK(black > want * 8 / 10 && black < want * 12 / 10);

    CHECK_EQ(jpeg_decode_fit("/sd/still_life.jpg", 100, 200, gray, &w, &h), JPEG_OK);
    CHECK(w == 100 && h == 75); /* fitted to the narrower side */
    CHECK_EQ(jpeg_decode_fit("/sd/still_life.jpg", 240, 60, gray, &w, &h), JPEG_OK);
    CHECK(w == 80 && h == 60);
    static uint8_t big[800 * 600];
    CHECK_EQ(jpeg_decode_fit("/sd/still_life.jpg", 800, 600, big, &w, &h), JPEG_OK);
    CHECK(w == 640 && h == 480); /* never enlarged */

    put("progressive.jpg");
    CHECK_EQ(jpeg_decode_fit("/sd/progressive.jpg", 240, 180, gray, &w, &h), JPEG_EKIND);
    CHECK_EQ(jpeg_decode_fit("/sd/nothing.jpg", 240, 180, gray, &w, &h), JPEG_EOPEN);
    put("damaged.jpg");
    CHECK(jpeg_decode_fit("/sd/damaged.jpg", 240, 180, gray, &w, &h) < 0);
    CHECK(fs_write_file("/sd/text.jpg", "hello", 5) == 0);
    CHECK_EQ(jpeg_decode_fit("/sd/text.jpg", 240, 180, gray, &w, &h), JPEG_EFORMAT);
    CHECK(strlen(jpeg_error_text(JPEG_EKIND)) > 0);
}

/* Hostile files: cut short and with bytes changed. Every call must return (any result). */
static void test_hostile(void)
{
    static uint8_t gray[240 * 240];
    static char copy[64 * 1024];
    int w, h;
    put("poster.jpg");
    int n = g_file_n;
    for (int cut = 2; cut < n; cut += cut < 700 ? 37 : 1531) {
        fs_write_file("/sd/cut.jpg", g_file, cut);
        CHECK(jpeg_decode_fit("/sd/cut.jpg", 240, 180, gray, &w, &h) <= 0);
    }
    uint32_t seed = 12345;
    for (int round = 0; round < 60; round++) {
        memcpy(copy, g_file, (size_t)n);
        for (int k = 0; k < 8; k++) { /* change a few bytes, often in the headers */
            seed = seed * 1103515245u + 12345u;
            int at = (int)((seed >> 8) % (uint32_t)(k < 4 ? 700 : n));
            copy[at] = (char)(seed >> 24);
        }
        fs_write_file("/sd/bad.jpg", copy, n);
        int rc = jpeg_decode_fit("/sd/bad.jpg", 240, 180, gray, &w, &h);
        CHECK(rc <= 0 && (rc < 0 || (w > 0 && w <= 240 && h > 0 && h <= 180)));
    }
}

static void test_expense_row(void)
{
    exp_rec_t r;
    const char *a = "2026-12-05,Meals,12.50,Card,Corner Cafe,Soup";
    CHECK(exp_db_parse_row(a, (int)strlen(a), &r));
    CHECK(r.date == dt_days_from_civil(2026, 12, 5) && r.cents == 1250);
    CHECK(!strcmp(r.category, "Meals") && !strcmp(r.payment, "Card") &&
          !strcmp(r.vendor, "Corner Cafe") && !strcmp(r.note, "Soup"));
    const char *b = "3f9a0c21d4e8b765,2026-11-19,Travel,\"1,234.00\"\r\n"; /* with an id */
    CHECK(exp_db_parse_row(b, (int)strlen(b), &r) && r.cents == 123400 && !r.vendor[0]);
    const char *c = "2026-11-19,,-3.20";
    CHECK(exp_db_parse_row(c, (int)strlen(c), &r) && r.cents == -320 &&
          !strcmp(r.category, "Other"));
    const char *bad[] = {"", "2026-11-19,Meals", "2026-13-01,Meals,1.00", "Meals,1.00,Cash",
                         "2026-11-19,Meals,lots", "2026-11-19,Meals,1.00\n2026-11-20,Meals,2.00",
                         "2026-11-19,Meals,1.00,Card,Cafe,Note,extra"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(!exp_db_parse_row(bad[i], (int)strlen(bad[i]), &r));
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_decode();
    test_hostile();
    test_expense_row();
    TEST_MAIN_END();
}
