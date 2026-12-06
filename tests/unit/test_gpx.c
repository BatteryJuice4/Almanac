/* test_gpx.c — GPS tracks as GPX (os/gpx.c): a new file, points added in batches with
 * the closing tags always at the end, a new segment, negative coordinates and heights,
 * and repair of a file cut short at any length (power lost during a write). Also the
 * great-circle distance (os/gps.c). */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"
#include "os/fs.h"
#include "os/gps.h"
#include "os/gpx.h"
#include "test.h"
#include "test_data.h"

#define PATH "/sd/track.gpx"
static char g_text[16384];

static int read_all(void)
{
    int n = fs_read_file(PATH, g_text, sizeof(g_text) - 1);
    g_text[n > 0 ? n : 0] = '\0';
    return n;
}

static int count(const char *pat)
{
    int k = 0;
    for (const char *p = g_text; (p = strstr(p, pat)); p++) {
        k++;
    }
    return k;
}

static bool ends_right(void)
{
    size_t n = strlen(g_text), t = strlen(GPX_TAIL);
    return n >= t && !strcmp(g_text + n - t, GPX_TAIL);
}

static gpx_pt_t pt(int i)
{
    gpx_pt_t p = {.lat_e7 = 515008000 + i * 100, .lon_e7 = -1274000 - i * 100, .has_ele = true,
                  .ele_cm = 1240 + i, .utc = (int64_t)dt_days_from_civil(2026, 12, 6) * 86400 + 36900 + i * 5};
    return p;
}

static void test_write(void)
{
    int64_t t0 = (int64_t)dt_days_from_civil(2026, 12, 6) * 86400 + 36900;
    CHECK_EQ(gpx_create(PATH, "2026-12-06 10:15", t0), 0);
    read_all();
    CHECK(strstr(g_text, "<gpx version=\"1.1\" creator=\"Almanac\"") != NULL);
    CHECK(strstr(g_text, "<time>2026-12-06T10:15:00Z</time>") != NULL);
    CHECK(ends_right());
    gpx_pt_t a[3] = {pt(0), pt(1), pt(2)};
    CHECK_EQ(gpx_append(PATH, a, 3, false), 0);
    read_all();
    CHECK_EQ(count("<trkpt "), 3);
    CHECK(ends_right());
    CHECK(strstr(g_text, "<trkpt lat=\"51.5008000\" lon=\"-0.1274000\"><ele>12.40</ele>"
                         "<time>2026-12-06T10:15:00Z</time></trkpt>") != NULL);
    gpx_pt_t b[2] = {pt(3), pt(4)};
    b[1].lat_e7 = -338600000; /* southern, below sea level */
    b[1].ele_cm = -405;
    b[1].has_ele = true;
    CHECK_EQ(gpx_append(PATH, b, 2, true), 0);
    read_all();
    CHECK_EQ(count("<trkpt "), 5);
    CHECK_EQ(count("<trkseg>"), 2);
    CHECK_EQ(count("</trkseg>"), 2);
    CHECK(strstr(g_text, "lat=\"-33.8600000\"") && strstr(g_text, "<ele>-4.05</ele>"));
    CHECK(ends_right());
    gpx_pt_t c = pt(5);
    c.has_ele = false;
    CHECK_EQ(gpx_append(PATH, &c, 1, false), 0);
    read_all();
    CHECK(strstr(g_text, "\"><time>2026-12-06T10:15:25Z") != NULL); /* no <ele> */
}

/* Cut the file at every length past the header: the next add repairs it and every point
 * that was whole is still there. */
static void test_repair(void)
{
    static char whole[16384];
    gpx_create(PATH, "t", 0);
    gpx_pt_t a[4] = {pt(0), pt(1), pt(2), pt(3)};
    gpx_append(PATH, a, 4, false);
    int n = read_all();
    memcpy(whole, g_text, (size_t)n + 1);
    const char *first = strstr(whole, "<trkseg>\n") + 9;
    for (int cut = (int)(first - whole); cut < n; cut++) {
        fs_write_file(PATH, whole, cut);
        int whole_pts = 0;
        for (const char *p = whole; (p = strstr(p, "</trkpt>\n")) && p + 9 <= whole + cut; p++) {
            whole_pts++;
        }
        gpx_pt_t e = pt(9);
        CHECK_EQ(gpx_append(PATH, &e, 1, false), 0);
        read_all();
        CHECK(ends_right());
        CHECK_EQ(count("<trkpt "), (cut >= n - (int)strlen(GPX_TAIL) ? 4 : whole_pts) + 1);
        CHECK_EQ(count("<trkseg>"), 1);
    }
    /* Not one of ours: refused, left alone */
    fs_write_file(PATH, "hello", 5);
    gpx_pt_t e = pt(0);
    CHECK(gpx_append(PATH, &e, 1, false) < 0);
    CHECK_EQ(read_all(), 5);
}

static void test_distance(void)
{
    double d = gps_distance_m(51.5007, -0.1246, 48.8584, 2.2945); /* Big Ben - Eiffel Tower */
    CHECK(fabs(d - 340600) < 2000);
    CHECK(gps_distance_m(10, 20, 10, 20) == 0);
    CHECK(fabs(gps_distance_m(0, 0, 0, 0.001) - 111.2) < 0.5);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_write();
    test_repair();
    test_distance();
    TEST_MAIN_END();
}
