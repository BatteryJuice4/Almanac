/*
 * air_log.h — the Air's log, PDA/air.csv on the card: one row per
 * sample, local time, a header line first, empty fields for what was not measured:
 *
 *   time,temp_c,humidity_pct,pressure_hpa,co2_ppm
 *   2026-12-01T09:15,21.4,45.2,1013.2,820
 *   2026-12-01T09:30,21.6,44.9,1013.0,
 *
 * Any spreadsheet opens it. Rows are only ever appended; reading takes just the end of the
 * file, so a log of years stays quick to show.
 */
#ifndef PDA_APPS_AIR_LOG_H
#define PDA_APPS_AIR_LOG_H

#include <stdbool.h>
#include <stdint.h>

#include "os/envsense.h"
#include "os/fs.h"

#define ALOG_PATH   FS_DATA_DIR "/air.csv"
#define ALOG_HEADER "time,temp_c,humidity_pct,pressure_hpa,co2_ppm"
#define ALOG_LINE_MAX 64

typedef struct {
    int64_t time;     /* local seconds (os/dt.h) */
    uint8_t has;      /* ENV_HAS_* */
    int16_t temp_dc;  /* tenths of a degree C */
    uint16_t rh_dpct; /* tenths of a percent */
    uint16_t press_dhpa; /* tenths of a hPa */
    uint16_t co2_ppm;
} alog_row_t;

/* A reading as a row (rounded to the tenths the file keeps). */
void alog_from_reading(const env_reading_t *r, int64_t local, alog_row_t *out);
/* The row as one CSV line, no newline. Returns its length. */
int alog_format(const alog_row_t *row, char *out, int cap);
/* Parses one line; false for the header or anything malformed. */
bool alog_parse(const char *line, alog_row_t *out);

/* Adds a row at the end (the file and its header are made if missing). 0 or HAL_FS_E*. */
int alog_append(const alog_row_t *row);
/* The rows from local time `since` on, oldest first, at most `cap` (the latest ones when
 * there are more). Reads only the end of the file. Returns the count, or HAL_FS_E*. */
int alog_load(int64_t since, alog_row_t *rows, int cap);
/* Deletes the log. */
int alog_clear(void);

#endif
