/*
 * gps_fake.c — a simulated GPS module (docs/gps.md): a u-blox MAX-M10S as it talks after
 * power-on, sending NMEA 0183 at 9600 baud once a second: RMC, GGA, GSA (GPS and Galileo)
 * and GSV per system, plus a TXT and a VTG that the PDA ignores.
 *
 * Scripts plug it in with `exp insert gps` and set what it reports: `gps at LAT LON
 * [ALT]`, `gps move SPEED_MPS HEADING` (it walks or drives from there, one step a
 * second), `gps fix none|2d|3d`, `gps sats N`, `gps clock ISO` (its own clock, to check
 * Set Clock), `gps garbage` (a burst of noise and a sentence with a wrong checksum).
 * Its clock starts at the simulated clock's time when it is plugged in.
 */
#include "gps_fake.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/dt.h"
#include "os/nmea.h"
#include "sim.h"

static bool s_on;
static double s_lat = 51.5008, s_lon = -0.1274, s_alt = 12.4;
static double s_speed, s_heading; /* m/s, degrees */
static int s_fix = 3, s_sats = 9;
static int64_t s_utc;      /* its clock at s_utc_ms */
static uint64_t s_utc_ms;  /* hal_time_ms() then */
static uint64_t s_next_ms; /* the next second's sentences (0: not started) */
static bool s_garbage;

void sim_gps_plugged(bool on)
{
    s_on = on;
    s_next_ms = 0;
    if (on) {
        s_utc = hal_rtc_get();
        s_utc_ms = hal_time_ms();
    }
}

static bool talking(void)
{
    return s_on && sim_link_powered(PDA_FEAT_LOCATION) && sim_link_feed(PDA_FEAT_LOCATION, NULL, 0) >= 0;
}

int32_t sim_gps_due_ms(void)
{
    if (!talking()) {
        s_next_ms = 0;
        return -1;
    }
    uint64_t now = hal_time_ms();
    if (!s_next_ms) {
        s_next_ms = now + 1000; /* the first output a second after power-on */
    }
    return s_next_ms <= now ? 0 : (int32_t)(s_next_ms - now);
}

static void send(const char *body)
{
    char line[128];
    int n = snprintf(line, sizeof(line), "$%s*%02X\r\n", body, nmea_checksum(body, (int)strlen(body)));
    sim_link_feed(PDA_FEAT_LOCATION, (const uint8_t *)line, n);
}

static void ddmm(double deg, bool lat, char *out, int cap, char *hemi)
{
    double a = fabs(deg);
    int d = (int)a;
    double m = (a - d) * 60.0;
    if (m >= 59.999995) { /* rounds up to the next degree */
        d++;
        m = 0;
    }
    snprintf(out, (size_t)cap, lat ? "%02d%08.5f" : "%03d%08.5f", d, m);
    *hemi = lat ? (deg < 0 ? 'S' : 'N') : (deg < 0 ? 'W' : 'E');
}

/* The satellites the fake sees: GPS 2..., Galileo 4...; the first s_sats are tracked
 * (an SNR), and of those up to 12 are used when there is a fix. */
typedef struct {
    int sys, prn, elev, az, snr;
} fsat_t;

static int sky(fsat_t *out)
{
    static const int gps_prn[] = {2, 5, 7, 9, 13, 15, 18, 20, 24, 29, 30};
    static const int gal_prn[] = {4, 11, 19, 26, 33};
    int n = 0;
    for (int i = 0; i < 11; i++, n++) {
        out[n] = (fsat_t){NMEA_SYS_GPS, gps_prn[i], 10 + (i * 37) % 75, (i * 83) % 360, -1};
    }
    for (int i = 0; i < 5; i++, n++) {
        out[n] = (fsat_t){NMEA_SYS_GALILEO, gal_prn[i], 15 + (i * 29) % 70, (i * 131 + 40) % 360, -1};
    }
    for (int i = 0; i < n && i < s_sats; i++) {
        out[i].snr = 22 + (out[i].elev * 23) / 90; /* higher, stronger */
    }
    return n;
}

/* Used in the fix: heard well enough (the weakest are left out, as a receiver does). */
static bool in_fix(const fsat_t *v)
{
    return s_fix && v->snr >= 27;
}

void sim_gps_tick(void)
{
    if (sim_gps_due_ms() != 0) {
        return;
    }
    s_next_ms += 1000;
    if (s_fix && s_speed > 0) { /* a step along the heading */
        double k = 3.14159265358979323846 / 180.0, r = 6371008.8;
        s_lat += s_speed * cos(s_heading * k) / r / k;
        s_lon += s_speed * sin(s_heading * k) / (r * cos(s_lat * k)) / k;
    }
    int64_t utc = s_utc + (int64_t)((hal_time_ms() - s_utc_ms) / 1000u);
    dt_t t;
    dt_from_secs(utc, &t);
    char tm[24], dm[24], la[24], lo[24], b[200], hl, ho;
    snprintf(tm, sizeof(tm), "%02d%02d%02d.00", t.hour, t.min, t.sec);
    snprintf(dm, sizeof(dm), "%02d%02d%02d", t.day, t.month, t.year % 100);
    ddmm(s_lat, true, la, sizeof(la), &hl);
    ddmm(s_lon, false, lo, sizeof(lo), &ho);
    if (s_garbage) { /* noise, then a sentence with a wrong checksum */
        static const char noise[] = "\x01\xff$GN,,\r\n#%&*\r\n$GNRMC,000000.00,A,0000.0,N*00\r\n";
        sim_link_feed(PDA_FEAT_LOCATION, (const uint8_t *)noise, (int)sizeof(noise) - 1);
        s_garbage = false;
    }
    fsat_t s[16];
    int ns = sky(s), used = 0;
    for (int i = 0; i < ns; i++) {
        used += in_fix(&s[i]);
    }
    used = used > 12 ? 12 : used;
    double hdop = used >= 4 ? 0.6 + 6.0 / used : 99.99;
    if (s_fix) {
        char course[12] = "", alt[12] = "";
        if (s_speed > 0.5) { /* no course while standing still, as u-blox does */
            snprintf(course, sizeof(course), "%.2f", s_heading);
        }
        if (s_fix == 3) {
            snprintf(alt, sizeof(alt), "%.1f", s_alt);
        }
        snprintf(b, sizeof(b), "GNRMC,%s,A,%s,%c,%s,%c,%.3f,%s,%s,,,A,V", tm, la, hl, lo, ho,
                 s_speed / 0.514444, course, dm);
        send(b);
        snprintf(b, sizeof(b), "GNGGA,%s,%s,%c,%s,%c,1,%02d,%.2f,%s,M,45.6,M,,", tm, la, hl, lo, ho,
                 used, hdop, alt);
        send(b);
    } else {
        snprintf(b, sizeof(b), "GNRMC,%s,V,,,,,,,%s,,,N,V", tm, dm);
        send(b);
        snprintf(b, sizeof(b), "GNGGA,%s,,,,,0,00,99.99,,,,,,", tm);
        send(b);
    }
    /* GSA per system: the used satellites */
    for (int sys = NMEA_SYS_GPS; sys <= NMEA_SYS_GALILEO; sys += 2) {
        int p = snprintf(b, sizeof(b), "GNGSA,A,%d", s_fix ? s_fix : 1);
        int k = 0;
        for (int i = 0; i < ns && k < 12; i++) {
            if (s[i].sys == sys && in_fix(&s[i])) {
                p += snprintf(b + p, sizeof(b) - (size_t)p, ",%02d", s[i].prn);
                k++;
            }
        }
        for (; k < 12; k++) {
            p += snprintf(b + p, sizeof(b) - (size_t)p, ",");
        }
        snprintf(b + p, sizeof(b) - (size_t)p, ",%.2f,%.2f,%.2f,%d", hdop * 1.3, hdop, hdop, sys);
        send(b);
    }
    /* GSV per system, four satellites a sentence */
    for (int sys = NMEA_SYS_GPS; sys <= NMEA_SYS_GALILEO; sys += 2) {
        int idx[16], m = 0;
        for (int i = 0; i < ns; i++) {
            if (s[i].sys == sys) {
                idx[m++] = i;
            }
        }
        int total = (m + 3) / 4;
        for (int g = 0; g < total; g++) {
            int p = snprintf(b, sizeof(b), "%sGSV,%d,%d,%02d", sys == NMEA_SYS_GPS ? "GP" : "GA", total,
                             g + 1, m);
            for (int j = g * 4; j < m && j < g * 4 + 4; j++) {
                const fsat_t *v = &s[idx[j]];
                p += snprintf(b + p, sizeof(b) - (size_t)p, ",%02d,%02d,%03d,", v->prn, v->elev, v->az);
                if (v->snr >= 0) {
                    p += snprintf(b + p, sizeof(b) - (size_t)p, "%02d", v->snr);
                }
            }
            snprintf(b + p, sizeof(b) - (size_t)p, ",%d", sys == NMEA_SYS_GPS ? 1 : 7);
            send(b);
        }
    }
    snprintf(b, sizeof(b), "GNVTG,,T,,M,%.3f,N,%.3f,K,%c", s_speed / 0.514444, s_speed * 3.6,
             s_fix ? 'A' : 'N');
    send(b);
}

bool sim_gps_command(int argc, char **argv, const char **why)
{
    *why = NULL;
    const char *sub = argv[0];
    if (!strcmp(sub, "at") && (argc == 3 || argc == 4)) {
        s_lat = strtod(argv[1], NULL);
        s_lon = strtod(argv[2], NULL);
        if (argc == 4) {
            s_alt = strtod(argv[3], NULL);
        }
        if (fabs(s_lat) > 90 || fabs(s_lon) > 180) {
            *why = "gps at: latitude -90..90, longitude -180..180";
            return false;
        }
    } else if (!strcmp(sub, "move") && argc == 3) {
        s_speed = strtod(argv[1], NULL);
        s_heading = fmod(strtod(argv[2], NULL), 360.0);
    } else if (!strcmp(sub, "fix") && argc == 2) {
        s_fix = !strcmp(argv[1], "3d") ? 3 : !strcmp(argv[1], "2d") ? 2 : !strcmp(argv[1], "none") ? 0 : -1;
        if (s_fix < 0) {
            s_fix = 3;
            *why = "gps fix: none, 2d or 3d";
            return false;
        }
    } else if (!strcmp(sub, "sats") && argc == 2) {
        s_sats = atoi(argv[1]);
        s_sats = s_sats < 0 ? 0 : s_sats > 16 ? 16 : s_sats;
    } else if (!strcmp(sub, "clock") && argc == 2) {
        int y, mo, d, h, mi, se;
        if (sscanf(argv[1], "%d-%d-%dT%d:%d:%d", &y, &mo, &d, &h, &mi, &se) != 6) {
            *why = "gps clock: YYYY-MM-DDTHH:MM:SS (UTC)";
            return false;
        }
        s_utc = (int64_t)dt_days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + se;
        s_utc_ms = hal_time_ms();
    } else if (!strcmp(sub, "garbage") && argc == 1) {
        s_garbage = true;
    } else {
        *why = "gps: at LAT LON [ALT] | move SPEED HEADING | fix none|2d|3d | sats N | clock ISO | garbage";
        return false;
    }
    return true;
}
