/* test_qrenc.c — os/qrenc.c: codes of every level and of versions from 1 to 40, drawn as a
 * picture and read back by an independent decoder (quirc, third_party/quirc, test only),
 * which must give back the same bytes, version and level. Also the capacities and a text
 * that does not fit. */
#include <stdio.h>
#include <string.h>

#include "os/qrenc.h"
#include "quirc.h"
#include "test.h"

static uint8_t g_bits[QRENC_BITS_MAX], g_work[QRENC_WORK_BYTES];
static uint8_t g_data[3000];

/* The standard's level numbers as quirc reports them (the format bits' values). */
static const int QUIRC_LEVEL[4] = {QUIRC_ECC_LEVEL_L, QUIRC_ECC_LEVEL_M, QUIRC_ECC_LEVEL_Q,
                                   QUIRC_ECC_LEVEL_H};

/* Encodes, draws (4 modules of quiet zone, `scale` pixels a module), decodes. */
static void round_trip(const uint8_t *d, int len, int level, int want_version)
{
    int size = qrenc_make(d, len, level, 1, g_bits, g_work);
    CHECK(size > 0);
    if (size <= 0) {
        return;
    }
    int ver = (size - 17) / 4;
    if (want_version) {
        CHECK_EQ(ver, want_version);
    }
    int scale = size > 100 ? 2 : 3;
    int px = (size + 8) * scale;
    struct quirc *q = quirc_new();
    CHECK(q && quirc_resize(q, px, px) == 0);
    int w, h;
    uint8_t *img = quirc_begin(q, &w, &h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int mx = x / scale - 4, my = y / scale - 4;
            bool dark =
                mx >= 0 && my >= 0 && mx < size && my < size && qrenc_dark(g_bits, size, mx, my);
            img[y * w + x] = dark ? 0 : 255;
        }
    }
    quirc_end(q);
    /* quirc may also see finder-like shapes in the data: one of the codes it finds must
     * read back right (and none may read back wrong) */
    int good = 0;
    for (int i = 0; i < quirc_count(q); i++) {
        struct quirc_code code;
        static struct quirc_data data;
        quirc_extract(q, i, &code);
        if (quirc_decode(&code, &data) != 0) {
            continue; /* not a code: a shape that looked like one */
        }
        CHECK_EQ(data.version, ver);
        CHECK_EQ(data.ecc_level, QUIRC_LEVEL[level]);
        CHECK_EQ(data.payload_len, len);
        CHECK(memcmp(data.payload, d, (size_t)len) == 0);
        good++;
    }
    if (good != 1) {
        fprintf(stderr, "level %d len %d version %d: %d of %d found codes read\n", level, len, ver,
                good, quirc_count(q));
    }
    CHECK_EQ(good, 1);
    quirc_destroy(q);
}

static void test_known_sizes(void)
{
    /* The standard's byte-mode capacities: version 1 holds 17 (L) / 14 (M) / 11 (Q) /
     * 7 (H) bytes, version 40 2953 / 2331 / 1663 / 1273. */
    CHECK_EQ(qrenc_capacity(QRENC_L), 2953);
    CHECK_EQ(qrenc_capacity(QRENC_M), 2331);
    CHECK_EQ(qrenc_capacity(QRENC_Q), 1663);
    CHECK_EQ(qrenc_capacity(QRENC_H), 1273);
    static const int V1[4] = {17, 14, 11, 7};
    for (int l = 0; l < 4; l++) {
        memset(g_data, 'a', sizeof(g_data));
        CHECK_EQ(qrenc_make(g_data, V1[l], l, 1, g_bits, g_work), 21);
        CHECK_EQ(qrenc_make(g_data, V1[l] + 1, l, 1, g_bits, g_work), 25);
    }
    CHECK_EQ(qrenc_make(g_data, 2954, QRENC_L, 1, g_bits, g_work), 0); /* too long */
}

static void test_round_trips(void)
{
    const char *hello = "https://example.org/almanac";
    for (int l = 0; l < 4; l++) {
        round_trip((const uint8_t *)hello, (int)strlen(hello), l, 0);
    }
    round_trip((const uint8_t *)"WIFI:T:WPA;S:Home;P:secret;;", 28, QRENC_M, 0);
    round_trip((const uint8_t *)"", 0, QRENC_M, 1);
    /* every version, filled to its last byte at a level, mixed bytes */
    for (int i = 0; i < (int)sizeof(g_data); i++) {
        g_data[i] = (uint8_t)(i * 37 + 11);
    }
    int lens[] = {17,   32,   53,   78,   106,  134,  154,  192,  230,  271,
                  321,  367,  425,  458,  520,  586,  644,  718,  792,  858,
                  929,  1003, 1091, 1171, 1273, 1367, 1465, 1528, 1628, 1732,
                  1840, 1952, 2068, 2188, 2303, 2431, 2563, 2699, 2809, 2953};
    for (int v = 1; v <= 40; v++) {
        round_trip(g_data, lens[v - 1], QRENC_L, v); /* version v's full capacity at L */
    }
    for (int l = 1; l < 4; l++) {
        for (int v = 1; v <= 40; v += 3) {
            round_trip(g_data, v * 10, l, 0);
        }
    }
}

int main(void)
{
    test_known_sizes();
    test_round_trips();
    TEST_MAIN_END();
}
