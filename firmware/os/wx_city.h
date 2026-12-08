/*
 * wx_city.h — where the built-in cities are (docs/weather.md "Location"): one for each of
 * the time-zone table's cities (os/tz.c), so the home city (the device's time zone) and
 * the World Clock's cities have a forecast. Coordinates to about 0.01°, plenty for a
 * forecast; the zones named after a country ("India", "China") use its capital.
 */
#ifndef PDA_OS_WX_CITY_H
#define PDA_OS_WX_CITY_H

#include <stdint.h>

typedef struct {
    const char *tz_id; /* the zone's IANA name in tz_zones */
    const char *name;  /* shown in Weather */
    int32_t lat, lon;  /* ten-thousandths of a degree */
} wx_city_t;

extern const wx_city_t wx_cities[];
extern const int wx_city_count;
/* Index of a zone's city, or -1 (UTC has none). */
int wx_city_find(const char *tz_id);

#endif
