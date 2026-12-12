/*
 * speed.h — running at a device's speed (--speed device, script `speed`, simlib's
 * simlib_set_speed): the OS thread's work is stretched by how much slower the device's
 * processor is than this PC's, and the device's display bus, card and flash take their
 * time, so apps feel as they will on the device.
 *
 * How: the processor time the OS thread uses between waits (the simulator's own drawing
 * and the PC's file calls left out) is multiplied by the device's slowness, measured as
 * os/bench.c's rounds a second here and on the device, and the storage's time is added; the
 * display's bus runs beside it, and a picture waits for the one before. Interactive, the thread sleeps for the difference before the next
 * frame shows and before it waits; headless, the virtual clock moves on by the device's
 * time instead. A device is a profile: built in (speed_device_names()) or a file of
 * key=value lines (docs/speed.md), so later, faster devices are one more profile.
 */
#ifndef SIM_SPEED_H
#define SIM_SPEED_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    char name[32];        /* "rev1" */
    char label[96];       /* "Almanac Rev 1: RP2350B at 150 MHz, 16 MB PSRAM" */
    unsigned cpu_mhz;     /* for the label only */
    double bench_rps;     /* bench_int rounds a second on the device (0: as this PC) */
    bool bench_measured;  /* false: an estimate until measured on the device */
    int psram_mb;         /* 8 or 16 */
    unsigned lcd_bus_hz;  /* the display's serial clock (0: no time) */
    unsigned sd_read_kbs, sd_write_kbs, sd_op_us;          /* microSD (/sd) */
    unsigned flash_read_kbs, flash_write_kbs, flash_op_us; /* internal flash (/flash) */
} speed_device_t;

/* The built-in devices' names, comma-separated ("pc, picoplus2w, rev0, rev1"). */
const char *speed_device_names(void);
/* Chooses a device by name or profile file; false (and the old one kept) if neither. */
bool speed_set_device(const char *name_or_file);
const speed_device_t *speed_device(void);

/* Device speed on or off (off: as fast as this PC, the default). Turning it on the first
 * time measures this PC (about a fifth of a second). */
void speed_set(bool on);
bool speed_on(void);
/* How many times slower the device is than this PC (1 when neither on nor watched, or
 * for "pc"). */
double speed_ratio(void);
/* bench_int rounds a second here. */
double speed_host_rps(void);
/* "rev1: 12.8x slower than this PC (estimate); 340 ms busy here = 4.35 s on the device". */
void speed_describe(char *out, int cap);

/* ---- Measuring without slowing down (Almanac Studio's Memory and Speed tab) ---- */
/* The device's time for a stretch of work, in milliseconds (host_ms: this PC's). */
typedef struct {
    double host_ms, cpu_ms, lcd_ms, storage_ms;
    int flushes; /* how often the display was updated */
    double kinstr; /* thousands of this PC's instructions (speed_count_instructions) */
} speed_work_t;
/* Counts the device's time while speed_on() is false too. */
void speed_watch(bool on);
/* Counts instructions too: the same each run, unlike times, so small changes show. False
 * where the system has no counter (only Linux has). The calling thread's, so on the OS's. */
bool speed_count_instructions(void);
/* The work since the last call, up to the last speed_sync(). */
void speed_take_work(speed_work_t *w);

/* ---- hooks (hal_sim.c, fs_posix.c): all do nothing while off and not watched ---- */
void speed_sync(void);   /* make up the device's time for the work since the last mark */
void speed_mark(void);   /* start counting again (after a wait) */
void speed_exclude_begin(void); /* the simulator's own work: not the device's */
void speed_exclude_end(void);
/* A flush that sent `lines` of the panel's own lines, each `line_px` long (the driver
 * sends only the lines that changed). */
void speed_lcd(int lines, int line_px, bool color);
/* How much longer the display's bus is busy with the last picture, in ms. The device sends it
 * while the app goes on, so only the next picture waits for it (speed_sync). 0 while off. */
uint32_t speed_lcd_left_ms(void);
void speed_fs(bool sd, bool write, int bytes); /* a read or write (bytes < 0: an open) */

#endif
