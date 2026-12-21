/*
 * battuse.h — what used the battery: how long each app was on screen, each background job
 * and background app ran, the radios, the front light, the module and the music player
 * were on, and the time spent off, each turned into an estimated charge (Settings ▸ Power ▸
 * Battery Use..., apps/settings/set_battuse.c).
 *
 * The Almanac has no fuel gauge and can't measure its current, so a share is time × a
 * typical current for each kind (BATTUSE_MA_*, tenths of a milliamp): estimates until the
 * parts are measured with the Power Profiler (docs/power-log.md), then set per device.
 *
 * Kept by local day in /flash/battuse.bin: BATTUSE_DAYS fixed blocks (day % BATTUSE_DAYS),
 * each a battuse_day_t written as it is in memory (little-endian), only today's held in RAM.
 * Names are the apps' and jobs' own (English, never translated: tr() them to show).
 */
#ifndef PDA_OS_BATTUSE_H
#define PDA_OS_BATTUSE_H

#include <stdbool.h>
#include <stdint.h>

#define BATTUSE_FILE    "/flash/battuse.bin"
#define BATTUSE_DAYS    14
#define BATTUSE_ITEMS   24
#define BATTUSE_NAME    20
#define BATTUSE_SAVE_S  600 /* today's block is written this often while on, and when off */
#define BATTUSE_MAGIC   0x55425441u /* "ATBU" */

/* Typical currents, tenths of a mA (estimates: see above). */
#define BATTUSE_MA_AWAKE   250 /* processor awake with the screen showing, no light */
#define BATTUSE_MA_BG      200 /* awake in the background, screen off */
#define BATTUSE_MA_LIGHT   200 /* the front light at full (duty = level²) */
#define BATTUSE_MA_WIFI    200 /* Wi-Fi on (power-save, connected or looking) */
#define BATTUSE_MA_BT      30  /* Bluetooth on */
#define BATTUSE_MA_MEDIA   150 /* decoding and the sound output */
#define BATTUSE_MA_MODULE  200 /* a module powered, when it doesn't say */
#define BATTUSE_MA_STANDBY 3   /* off (the sleep budget, CLAUDE.md §3) */
#define BATTUSE_MA_CELL    15  /* a modem idle on the network, listening every 1.28-2.56 s */
#define BATTUSE_MA_CALL    2500 /* a modem in a VoLTE call (docs/phone.md "Battery life") */
#define BATTUSE_MA_NAP     5    /* closed and asleep in place: the chip, PSRAM and the small screen */
#define BATTUSE_MA_TORCH   1500 /* the flashlight at full (duty = level²) */
#define BATTUSE_MA_LIDLIGHT 50  /* the lid screen's front light at full (a few small LEDs) */

typedef enum {
    BU_APP = 1, /* on screen */
    BU_BG,      /* in the background: a job, a card app's run, dozing for GPS or music */
    BU_WIFI,
    BU_BT,
    BU_LIGHT,
    BU_MEDIA,
    BU_MODULE,
    BU_STANDBY,
    BU_CELL,    /* the modem: on the network (on or off), and calls */
    BU_TORCH,   /* the flashlight */
    BU_KINDS
} battuse_kind_t;

typedef struct {
    char name[BATTUSE_NAME];
    uint8_t kind;  /* battuse_kind_t */
    uint8_t pad;
    uint16_t times; /* background runs and wakes */
    uint32_t secs;
    uint32_t charge; /* tenths of a mA × seconds */
} battuse_item_t;

typedef struct {
    uint32_t magic;
    int32_t day;     /* local days since 1970 */
    uint32_t off_at; /* UTC seconds when it turned off (0: on): the time off is Standby */
    uint16_t n;
    uint16_t pad;
    battuse_item_t item[BATTUSE_ITEMS];
} battuse_day_t;

void battuse_init(void); /* at start: today's block, and the time off since the last */

/* Who is using the device now: up to 3 names sharing the processor's time (several
 * background jobs at once), kind BU_APP or BU_BG; n = 0: nobody (nothing is counted for the
 * processor). A BU_BG holder counts one run each time it is set. */
void battuse_hold(battuse_kind_t kind, const char *const *names, int n);
/* (BU_STANDBY: a closed phone asleep in place, at BATTUSE_MA_NAP.) */
void battuse_hold_one(battuse_kind_t kind, const char *name);

/* Adds the time since the last call (often: cheap when under a second has passed). */
void battuse_tick(void);
/* Before turning off or dozing: counts up to now and writes today's block; off: from now on
 * the time is Standby (until battuse_init after waking). */
void battuse_save(bool off);

/* Adds secs at tenth_ma to name/kind today (also for tests). */
void battuse_add(battuse_kind_t kind, const char *name, uint32_t secs, uint32_t tenth_ma, int times);

/* The days ending today, newest first, into out (at most max): the number read. */
int battuse_read(battuse_day_t *out, int max);

/* The share list for the page: items summed by name over days, largest charge first. */
typedef struct {
    char name[BATTUSE_NAME];
    uint32_t charge;
    uint32_t secs[BU_KINDS]; /* by kind */
    uint32_t times;
} battuse_sum_t;
int battuse_sum(const battuse_day_t *days, int ndays, battuse_sum_t *out, int max, uint64_t *total);

#endif
