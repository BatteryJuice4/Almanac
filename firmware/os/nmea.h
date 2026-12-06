/*
 * nmea.h — NMEA 0183 sentences from a GPS receiver (docs/gps.md): RMC (position, speed,
 * date and time), GGA (fix quality, altitude, satellites used), GSA (2D/3D, DOP, which
 * satellites are used) and GSV (satellites in view), from any talker (GP, GL, GA, GB, BD,
 * GQ, GN). Other sentences are counted and ignored.
 *
 * Bytes go in as they come from the UART; a sentence is used only if it is complete, at
 * most NMEA_LINE_MAX characters and its checksum is right. No allocation.
 */
#ifndef PDA_OS_NMEA_H
#define PDA_OS_NMEA_H

#include <stdbool.h>
#include <stdint.h>

#define NMEA_LINE_MAX 100 /* the standard says 82; u-blox's longest GSV is under 90 */
#define NMEA_SATS_MAX 48  /* satellites in view, all systems */
#define NMEA_USED_MAX 32

/* What a feed completed (bits). */
enum { NMEA_RMC = 1, NMEA_GGA = 2, NMEA_GSA = 4, NMEA_GSV = 8 };

/* Satellite systems (NMEA 4.10 system ids). */
enum { NMEA_SYS_GPS = 1, NMEA_SYS_GLONASS, NMEA_SYS_GALILEO, NMEA_SYS_BEIDOU, NMEA_SYS_QZSS };

typedef struct {
    bool valid;      /* RMC status A: the position below is current */
    uint8_t fix;     /* 0 none, 2 = 2D, 3 = 3D (GSA; 3 assumed from GGA with altitude) */
    double lat, lon; /* degrees, + north / + east */
    bool has_alt;
    float alt_m;     /* above mean sea level (GGA) */
    float speed_mps; /* over ground (RMC) */
    bool has_course;
    float course_deg; /* true, 0..360 (RMC; empty when standing still) */
    float hdop;       /* 0: unknown */
    int sats_used;    /* GGA */
    bool has_time;
    int64_t utc;      /* seconds since 1970 (RMC date and time) */
    uint16_t utc_ms;
} nmea_fix_t;

typedef struct {
    uint8_t sys;  /* NMEA_SYS_* */
    uint16_t prn; /* satellite number as the receiver gives it */
    int8_t elev;  /* degrees, -1 unknown */
    int16_t az;   /* degrees, -1 unknown */
    int8_t snr;   /* dB-Hz, -1 not tracked */
    bool used;    /* in the fix (GSA) */
} nmea_sat_t;

typedef struct {
    char line[NMEA_LINE_MAX + 1];
    int n;          /* characters in line; -1 while skipping a too-long one */
    nmea_fix_t fix; /* the latest */
    nmea_sat_t sats[NMEA_SATS_MAX];
    int nsats;
    struct {
        uint8_t sys;
        uint16_t prn;
    } used[NMEA_USED_MAX];
    int nused;
    char prev[4];       /* the last sentence's type ("GSA"...) */
    uint32_t good, bad; /* sentences used / refused (checksum, length, format) */
} nmea_t;

void nmea_init(nmea_t *m);
/* Feeds bytes; returns the NMEA_* bits of the sentences completed. */
unsigned nmea_feed(nmea_t *m, const uint8_t *data, int len);
/* One sentence, "$...*hh" without the line end (tests, and nmea_feed). */
unsigned nmea_line(nmea_t *m, const char *line);
/* The checksum to send after '*': XOR of the characters between '$' and '*'. */
uint8_t nmea_checksum(const char *body, int len);

#endif /* PDA_OS_NMEA_H */
