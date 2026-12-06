/*
 * gps.h — the GPS module's service (docs/gps.md): the latest position from its NMEA
 * output, the satellites, setting the clock, recording a track to a GPX file in
 * PDA/tracks/, and the location for apps (pda_location).
 *
 * It runs in the OS, not the GPS app, so a recording goes on in other apps and while the
 * device dozes with the screen off (os.c). While recording, or while an app has asked
 * for the location, the module is kept powered (exp_keep_on); otherwise it is on only
 * while the GPS app runs (EXP_FLAG_APP_POWER).
 *
 * Settings: "gps.track" the file being recorded ("" none; a recording survives a
 * restart), "gps.every" seconds between track points.
 */
#ifndef PDA_OS_GPS_H
#define PDA_OS_GPS_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/nmea.h"

#define GPS_TRACK_DIR "/sd/PDA/tracks"
#define GPS_FRESH_MS  3000 /* a fix older than this is not current */

/* To the GPS app (and an app that asked for the location): EVT_EXP with this ctl.id
 * after each second's sentences (ctl.value: NMEA_* bits). */
enum { GPS_EV_UPDATE = 120 };

typedef struct {
    char file[40];    /* "2026-12-06_101500.gpx" */
    uint32_t points;
    double dist_m;
    int64_t start, last; /* UTC of the first and the latest point (0: none yet) */
    uint16_t dropped;    /* points lost (the card was away too long) */
} gps_track_t;

void gps_init(void);       /* at start: a recording that was on goes on */
bool gps_present(void);    /* a GPS module is in and identified */
bool gps_on(void);         /* and powered, so it is talking */
const nmea_fix_t *gps_fix(void);
bool gps_fix_current(void); /* a valid fix less than GPS_FRESH_MS old */
const nmea_sat_t *gps_sats(int *n);

/* Sets the RTC from the GPS time. False if there is no current fix. */
bool gps_set_clock(void);

/* Recording. Start: false and a reason if it cannot (no module, no card). */
bool gps_record_start(const char **why);
void gps_record_stop(void);
bool gps_recording(void);
const gps_track_t *gps_track(void);
int gps_every(void); /* seconds between points */
void gps_set_every(int secs);
void gps_flush(void); /* buffered points to the card now (before turning off, USB) */

/* An app wants the location: keeps the module on until gps_want(false) (the app stops). */
void gps_want(bool on);

/* The OS passes EVT_EXP and EVT_USB here first; true if used up. */
bool gps_handle(const evt_t *e);

/* Great-circle distance in metres. */
double gps_distance_m(double lat1, double lon1, double lat2, double lon2);

#endif /* PDA_OS_GPS_H */
