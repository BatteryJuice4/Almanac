/*
 * gpx.h — GPS tracks as GPX 1.1 files (docs/gps.md): one track, points added a few at a
 * time while recording.
 *
 * The file always ends with GPX_TAIL (the closing tags), so a PC can read it at any
 * moment. Adding points cuts the tail off, writes the points and the tail again. A file
 * cut short (power lost during a write) is repaired at the next add: it is cut after its
 * last whole point.
 */
#ifndef PDA_OS_GPX_H
#define PDA_OS_GPX_H

#include <stdbool.h>
#include <stdint.h>

#define GPX_TAIL "  </trkseg>\n </trk>\n</gpx>\n"

typedef struct {
    int32_t lat_e7, lon_e7; /* degrees x 10^7 */
    int32_t ele_cm;         /* metres x 100, above mean sea level */
    bool has_ele;
    int64_t utc; /* seconds since 1970 */
} gpx_pt_t;

/* A new track file (replacing any file at path). name: the track's name. 0 or an error. */
int gpx_create(const char *path, const char *name, int64_t utc);
/* Adds points (new_segment: after a gap, e.g. the fix was lost). 0 or an error. */
int gpx_append(const char *path, const gpx_pt_t *pts, int n, bool new_segment);
/* One point as GPX ("   <trkpt ...>...</trkpt>\n") into out; its length. */
int gpx_format_point(const gpx_pt_t *p, char *out, int cap);

#endif /* PDA_OS_GPX_H */
