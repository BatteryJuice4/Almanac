/* test_weather.c — the Weather Station's log (apps/weather/weather_log.c): rows written
 * and read back, the header, empty fields, malformed lines, reading only the end. */
#include <string.h>

#include "apps/weather/weather_log.h"
#include "os/dt.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

static char s_buf[8192];

static int64_t at(int y, int mo, int d, int h, int mi)
{
    dt_t t = {0};
    t.year = (int16_t)y;
    t.month = (int8_t)mo;
    t.day = (int8_t)d;
    t.hour = (int8_t)h;
    t.min = (int8_t)mi;
    return dt_to_secs(&t);
}

static void test_format_parse(void)
{
    env_reading_t r = {ENV_HAS_TEMP | ENV_HAS_HUMIDITY | ENV_HAS_PRESSURE | ENV_HAS_CO2,
                       21449, 45250, 101325, 820};
    wlog_row_t row, back;
    wlog_from_reading(&r, at(2026, 12, 1, 9, 15) + 42, &row); /* seconds dropped */
    char line[WLOG_LINE_MAX];
    wlog_format(&row, line, sizeof(line));
    CHECK(!strcmp(line, "2026-12-01T09:15,21.4,45.3,1013.3,820"));
    CHECK(wlog_parse(line, &back));
    CHECK_EQ(back.time, at(2026, 12, 1, 9, 15));
    CHECK_EQ(back.has, row.has);
    CHECK_EQ(back.temp_dc, 214);
    CHECK_EQ(back.rh_dpct, 453);
    CHECK_EQ(back.press_dhpa, 10133);
    CHECK_EQ(back.co2_ppm, 820);

    /* Below zero, and missing values. */
    env_reading_t cold = {ENV_HAS_TEMP | ENV_HAS_PRESSURE, -3460, 0, 98760, 0};
    wlog_from_reading(&cold, at(2026, 1, 2, 23, 59), &row);
    wlog_format(&row, line, sizeof(line));
    CHECK(!strcmp(line, "2026-01-02T23:59,-3.5,,987.6,"));
    CHECK(wlog_parse(line, &back));
    CHECK_EQ(back.has, ENV_HAS_TEMP | ENV_HAS_PRESSURE);
    CHECK_EQ(back.temp_dc, -35);

    /* A spreadsheet may write more decimals or drop them. */
    CHECK(wlog_parse("2026-12-01T10:00,21,45.25,1013.25,600", &back));
    CHECK_EQ(back.temp_dc, 210);
    CHECK_EQ(back.rh_dpct, 452);
    CHECK_EQ(back.press_dhpa, 10132);

    /* Not rows. */
    CHECK(!wlog_parse(WLOG_HEADER, &back));
    CHECK(!wlog_parse("", &back));
    CHECK(!wlog_parse("2026-13-01T10:00,1,2,1000,3", &back));
    CHECK(!wlog_parse("2026-12-01T10:00,hot,2,1000,3", &back));
    CHECK(!wlog_parse("2026-12-01T10:00,1,2,1000,3.5", &back)); /* ppm are whole */
    CHECK(!wlog_parse("2026-12-01T10:00,1,150,1000,3", &back)); /* 150 %RH */
    CHECK(!wlog_parse("2026-12-01T10:00,1,2,50,3", &back));      /* 50 hPa */
}

static void test_file(void)
{
    /* Appending makes the file with its header. */
    wlog_row_t row = {at(2026, 12, 1, 0, 0), ENV_HAS_TEMP, 200, 0, 0, 0};
    CHECK_EQ(wlog_append(&row), 0);
    row.time += 900;
    row.temp_dc = 205;
    CHECK_EQ(wlog_append(&row), 0);
    int n = fs_read_file(WLOG_PATH, s_buf, sizeof(s_buf));
    CHECK(n > 0);
    CHECK(!strcmp(s_buf, WLOG_HEADER "\n2026-12-01T00:00,20.0,,,\n2026-12-01T00:15,20.5,,,\n"));

    wlog_row_t rows[8];
    CHECK_EQ(wlog_load(0, rows, 8), 2);
    CHECK_EQ(rows[1].temp_dc, 205);
    CHECK_EQ(wlog_load(at(2026, 12, 1, 0, 10), rows, 8), 1); /* since */

    /* A long log: only the end is read, the latest rows kept, oldest first. */
    for (int i = 2; i < 400; i++) {
        row.time = at(2026, 12, 1, 0, 0) + i * 900;
        row.temp_dc = (int16_t)i;
        CHECK_EQ(wlog_append(&row), 0);
    }
    CHECK_EQ(wlog_load(0, rows, 8), 8);
    CHECK_EQ(rows[0].temp_dc, 392);
    CHECK_EQ(rows[7].temp_dc, 399);

    /* A broken line in the middle is skipped. */
    int fd = hal_fs_open(WLOG_PATH, HAL_FS_WRITE | HAL_FS_APPEND);
    hal_fs_write(fd, "garbage,,\n", 10);
    hal_fs_close(fd);
    row.time += 900;
    row.temp_dc = 400;
    wlog_append(&row);
    CHECK_EQ(wlog_load(0, rows, 8), 8);
    CHECK_EQ(rows[7].temp_dc, 400);

    CHECK_EQ(wlog_clear(), 0);
    CHECK(!fs_exists(WLOG_PATH));
    CHECK_EQ(wlog_load(0, rows, 8), 0);
    CHECK_EQ(wlog_clear(), 0); /* nothing to clear is fine */
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_format_parse();
    test_file();
    TEST_MAIN_END();
}
