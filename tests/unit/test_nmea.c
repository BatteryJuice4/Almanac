/* test_nmea.c — NMEA sentences (os/nmea.c): RMC, GGA, GSA, GSV from u-blox-style output,
 * checksums, the hemispheres, time, satellites of several systems and which are used,
 * a lost fix, and hostile input (bad checksums, long lines, broken fields, noise, every
 * cut of a good stream) without a crash. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "os/dt.h"
#include "os/nmea.h"
#include "test.h"

/* "$BODY*hh" with the right checksum. */
static const char *S(const char *body)
{
    static char out[4][160];
    static int k;
    char *o = out[k++ & 3];
    snprintf(o, 160, "$%s*%02X", body, nmea_checksum(body, (int)strlen(body)));
    return o;
}

static bool near(double a, double b, double eps)
{
    return fabs(a - b) < eps;
}

static void test_fix(void)
{
    nmea_t m;
    nmea_init(&m);
    /* 51°30.0480' N, 0°7.6440' W = 51.5008, -0.1274 (Westminster) */
    CHECK_EQ(nmea_line(&m, S("GNRMC,101530.00,A,5130.04800,N,00007.64400,W,1.944,77.52,061226,,,A,V")),
             NMEA_RMC);
    CHECK(m.fix.valid);
    CHECK(near(m.fix.lat, 51.5008, 1e-6) && near(m.fix.lon, -0.1274, 1e-6));
    CHECK(near(m.fix.speed_mps, 1.0, 0.001)); /* 1.944 knots */
    CHECK(m.fix.has_course && near(m.fix.course_deg, 77.52, 0.01));
    CHECK(m.fix.has_time && m.fix.utc == (int64_t)dt_days_from_civil(2026, 12, 6) * 86400 + 36930);
    CHECK_EQ(nmea_line(&m, S("GNGGA,101530.00,5130.04800,N,00007.64400,W,1,09,0.92,12.4,M,45.6,M,,")),
             NMEA_GGA);
    CHECK(m.fix.has_alt && near(m.fix.alt_m, 12.4, 0.01));
    CHECK_EQ(m.fix.sats_used, 9);
    CHECK(near(m.fix.hdop, 0.92, 0.001));
    CHECK_EQ(m.fix.fix, 3);

    /* Southern and eastern hemispheres; no course while standing still */
    nmea_line(&m, S("GPRMC,235959.50,A,3351.6000,S,15112.6000,E,0.0,,311299,,,A"));
    CHECK(near(m.fix.lat, -33.86, 1e-6) && near(m.fix.lon, 151.21, 1e-6));
    CHECK(!m.fix.has_course);
    CHECK(m.fix.utc == (int64_t)dt_days_from_civil(1999, 12, 31) * 86400 + 86399);
    CHECK_EQ(m.fix.utc_ms, 500);

    /* The fix lost: RMC status V, GGA quality 0 */
    nmea_line(&m, S("GNRMC,101531.00,V,,,,,,,061226,,,N,V"));
    CHECK(!m.fix.valid && m.fix.fix == 0 && m.fix.has_time);
    nmea_line(&m, S("GNGGA,101531.00,,,,,0,00,99.99,,,,,,"));
    CHECK(!m.fix.has_alt && m.fix.fix == 0);
}

static void test_sats(void)
{
    nmea_t m;
    nmea_init(&m);
    /* GSA per system (NMEA 4.10 system id at the end), then GSV per talker */
    CHECK_EQ(nmea_line(&m, S("GNGSA,A,3,05,13,15,,,,,,,,,,1.60,0.92,1.31,1")), NMEA_GSA);
    CHECK_EQ(nmea_line(&m, S("GNGSA,A,3,71,,,,,,,,,,,,1.60,0.92,1.31,2")), NMEA_GSA);
    CHECK_EQ(m.fix.fix, 3);
    CHECK_EQ(m.nused, 4);
    CHECK_EQ(nmea_line(&m, S("GPGSV,2,1,05,05,45,123,40,13,30,045,35,15,60,270,42,20,10,010,,1")), 0);
    CHECK_EQ(nmea_line(&m, S("GPGSV,2,2,05,29,05,300,18,1")), NMEA_GSV);
    CHECK_EQ(nmea_line(&m, S("GLGSV,1,1,02,71,50,100,38,72,20,200,,1")), NMEA_GSV);
    CHECK_EQ(m.nsats, 7);
    int used = 0, tracked = 0;
    for (int i = 0; i < m.nsats; i++) {
        used += m.sats[i].used;
        tracked += m.sats[i].snr >= 0;
    }
    CHECK_EQ(used, 4); /* GPS 5, 13, 15 and GLONASS 71 */
    CHECK_EQ(tracked, 5);
    CHECK(m.sats[0].sys == NMEA_SYS_GPS && m.sats[0].prn == 5 && m.sats[0].elev == 45 &&
          m.sats[0].az == 123 && m.sats[0].snr == 40);
    /* The next epoch: GPS's list replaced, GLONASS's kept */
    nmea_line(&m, S("GNRMC,101532.00,A,5130.04800,N,00007.64400,W,0.0,,061226,,,A,V"));
    nmea_line(&m, S("GNGSA,A,3,05,,,,,,,,,,,,2.0,1.1,1.6,1"));
    nmea_line(&m, S("GPGSV,1,1,01,05,46,124,41,1"));
    CHECK_EQ(m.nsats, 3);
    used = 0;
    for (int i = 0; i < m.nsats; i++) {
        used += m.sats[i].used;
    }
    CHECK_EQ(used, 1); /* the new GSA list: only GPS 5 */
}

static void test_feed(void)
{
    nmea_t m;
    nmea_init(&m);
    char stream[600];
    snprintf(stream, sizeof(stream), "garbage\r\n%s\r\n%s\r\n$GNTXT,01,01,02,u-blox*00\r\n%s\n",
             S("GNRMC,101530.00,A,5130.04800,N,00007.64400,W,0.0,,061226,,,A,V"),
             S("GNGGA,101530.00,5130.04800,N,00007.64400,W,1,05,1.2,10.0,M,45.6,M,,"),
             S("GNVTG,,T,,M,0.0,N,0.0,K,A"));
    unsigned got = nmea_feed(&m, (const uint8_t *)stream, (int)strlen(stream));
    CHECK_EQ(got, NMEA_RMC | NMEA_GGA);
    CHECK_EQ(m.good, 3u); /* RMC, GGA, VTG (not needed, fine) */
    CHECK_EQ(m.bad, 1u);  /* the TXT's wrong checksum */
    /* Byte by byte: the same */
    nmea_t b;
    nmea_init(&b);
    got = 0;
    for (size_t i = 0; i < strlen(stream); i++) {
        got |= nmea_feed(&b, (const uint8_t *)stream + i, 1);
    }
    CHECK_EQ(got, NMEA_RMC | NMEA_GGA);
    CHECK(near(b.fix.lat, m.fix.lat, 1e-9));
    /* Every cut of the stream: no crash, nothing odd */
    for (size_t cut = 0; cut < strlen(stream); cut++) {
        nmea_t c;
        nmea_init(&c);
        nmea_feed(&c, (const uint8_t *)stream, (int)cut);
        CHECK(!c.fix.valid || near(c.fix.lat, 51.5008, 1e-6));
    }
}

static void test_hostile(void)
{
    nmea_t m;
    nmea_init(&m);
    const char *bad[] = {
        "$GNRMC,101530.00,A,5130.04800,N,00007.64400,W,0.0,,061226,,,A,V*00", /* checksum */
        "GNRMC,101530.00,A*12",                                              /* no $ */
        "$*00",
        "$GNRMC",
        "$GNRMC*zz",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        CHECK_EQ(nmea_line(&m, bad[i]), 0);
    }
    CHECK_EQ(m.bad, 5u);
    /* Right checksums, wrong contents: refused or ignored, never used */
    const char *odd[] = {
        "GNRMC,101530.00,A,9130.00000,N,00007.64400,W,0.0,,061226,,,A,V", /* lat > 90 */
        "GNRMC,101530.00,A,5160.00000,N,00007.64400,W,0.0,,061226,,,A,V", /* 60 minutes */
        "GNRMC,101530.00,A,5130.04800,X,00007.64400,W,0.0,,061226,,,A,V", /* hemisphere */
        "GNRMC,101530.00,A,51a0.04800,N,00007.64400,W,0.0,,061226,,,A,V",
        "GNRMC,101530.00,A,5130.04800,N,18100.00000,E,0.0,,061226,,,A,V", /* lon > 180 */
        "GNRMC,251530.00,A,5130.04800,N,00007.64400,W,0.0,,321326,,,A,V", /* time, date */
        "GNGGA,1,2,3",
        "GPGSV,2,3,05,05,45,123,40", /* message 3 of 2 */
        "GPGSV,1,1,99,999999,95,999,999",
        "GNGSA,A,7,05,,,,,,,,,,,,1,1,1",
        "GNRMC,,A,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,,", /* too many fields */
    };
    for (size_t i = 0; i < sizeof(odd) / sizeof(odd[0]); i++) {
        nmea_line(&m, S(odd[i]));
        CHECK(!m.fix.valid);
    }
    for (int i = 0; i < m.nsats; i++) {
        CHECK(m.sats[i].prn <= 999 && m.sats[i].elev <= 90 && m.sats[i].snr <= 99);
    }
    /* A line far too long, then a good one: the good one is read */
    char longl[400];
    memset(longl, 'A', sizeof(longl));
    longl[0] = '$';
    nmea_feed(&m, (const uint8_t *)longl, sizeof(longl));
    char good[160];
    snprintf(good, sizeof(good), "\r\n%s\r\n",
             S("GNRMC,101530.00,A,5130.04800,N,00007.64400,W,0.0,,061226,,,A,V"));
    CHECK_EQ(nmea_feed(&m, (const uint8_t *)good, (int)strlen(good)), NMEA_RMC);
    CHECK(m.fix.valid);
    /* Random bytes: nothing crashes, nothing comes out valid */
    nmea_t r;
    nmea_init(&r);
    uint32_t seed = 7;
    uint8_t junk[4096];
    for (size_t i = 0; i < sizeof(junk); i++) {
        seed = seed * 1103515245u + 12345u;
        junk[i] = (uint8_t)(seed >> 16);
        if ((seed >> 8) % 23 == 0) {
            junk[i] = (seed >> 9) % 2 ? '$' : ',';
        }
    }
    nmea_feed(&r, junk, sizeof(junk));
    CHECK(!r.fix.valid);
}

int main(void)
{
    test_fix();
    test_sats();
    test_feed();
    test_hostile();
    TEST_MAIN_END();
}
