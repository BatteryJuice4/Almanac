/*
 * powerlog.h — the power history: when the device turned on and off, woke in the
 * background, was plugged in or unplugged, with the battery at each, and a battery reading
 * every POWERLOG_SAMPLE_S while on. Read by pda_power_history() (Power Log, a card app).
 *
 * Kept in /flash/powerlog.bin as 8-byte records appended one at a time (no RAM buffer):
 *   uint32 time (UTC seconds), uint8 kind (PWRLOG_*), int8 percent (-1 unknown),
 *   uint16 millivolts (0 unknown), little-endian.
 * When the file passes 2 * POWERLOG_MAX records, the next start keeps the newest
 * POWERLOG_MAX. Writes are skipped while the clock is unset (before 2020).
 */
#ifndef PDA_OS_POWERLOG_H
#define PDA_OS_POWERLOG_H

#include <stdbool.h>
#include <stdint.h>

#define POWERLOG_FILE     "/flash/powerlog.bin"
#define POWERLOG_MAX      1024
#define POWERLOG_SAMPLE_S (30 * 60)

/* The same values as pda.h's PDA_PWR_* (checked in os/pda_abi.c). */
enum {
    PWRLOG_START = 1,  /* a cold start (battery in, reset, new firmware) */
    PWRLOG_ON,         /* turned on by the user */
    PWRLOG_ALARM,      /* woken by an alarm */
    PWRLOG_BACKGROUND, /* woken for background work, screen off (os/bgwake.c) */
    PWRLOG_OFF,        /* turned off (or dozing while the GPS records) */
    PWRLOG_PLUG,       /* outside power came (USB or a charging pad) */
    PWRLOG_UNPLUG,     /* ... and went */
    PWRLOG_SAMPLE,     /* a reading while on */
};

typedef struct {
    uint32_t time;
    uint8_t kind;
    int8_t percent;
    uint16_t mv;
} powerlog_rec_t;

/* At start: trims the file if it is long. */
void powerlog_init(void);
/* Adds a record with the battery as it is now. */
void powerlog_note(int kind);
/* Notes plugging in and unplugging (on EVT_POWER) and a reading every POWERLOG_SAMPLE_S. */
void powerlog_power_changed(void);
void powerlog_tick(void);
/* The newest records, at most max, oldest first. Returns how many, or HAL_FS_E*. */
int powerlog_read(powerlog_rec_t *out, int max);
/* About how many hours `percent` lasts at the rate these records show while on battery
 * (charging left out); -1 while they say too little (under 12 hours or 3 %). */
int powerlog_hours_left(const powerlog_rec_t *r, int n, int percent);

#endif
