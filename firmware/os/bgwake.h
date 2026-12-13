/*
 * bgwake.h — background jobs that run on a schedule, also while the device is off: Mail's
 * timed checks (docs/mail.md "When it checks"), the weather-alert check (os/wxwatch.c) and
 * the nightly backup (os/backup.h: at 3, no Wi-Fi).
 *
 * Each job's last run is an RTC time (seconds), kept through turning off in the OS's
 * resume record, so a job is due `interval` after its last run however often the device
 * is woken in between. While on, the jobs run from their own ticks. When turning off, the
 * OS sets the wake time to the earlier of the next alarm and bgwake_next(); woken by that
 * timer (and no alarm due), it starts without the screen, lets Wi-Fi join, runs every job
 * due within BGWAKE_BATCH_S (one wake, one Wi-Fi join), and turns off again (os.c,
 * docs/power.md "Background wakes"). A tap or a button meanwhile wakes it fully.
 * Mail and weather are not scheduled while Wi-Fi is off.
 */
#ifndef PDA_OS_BGWAKE_H
#define PDA_OS_BGWAKE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { BG_MAIL, BG_WEATHER, BG_BACKUP, BG_JOBS } bg_job_t;

#define BGWAKE_BATCH_S (10 * 60) /* jobs due this soon run with the one that woke it */
#define BGWAKE_RETRY_S (5 * 60)  /* after a failed attempt (no Wi-Fi, no answer) */
#define BGWAKE_WIFI_MS 20000     /* a background wake waits this long for Wi-Fi */
#define BGWAKE_MAX_MS  90000     /* and this long in all before turning off again */

/* The interval of a job turned on, in seconds; 0 when it is off (or can't run). */
int32_t bgwake_interval(bg_job_t j);
/* When the job is next due (RTC seconds), -1 if it is off. */
int64_t bgwake_due(bg_job_t j);
/* The earliest due job that could run, or -1 (Wi-Fi off: only the backup can). */
int64_t bgwake_next(void);
void bgwake_ran(bg_job_t j);                 /* an attempt started now */
void bgwake_retry(bg_job_t j, int32_t secs); /* try again in secs (a failed attempt) */
void bgwake_soon(bg_job_t j, int32_t secs);  /* due in secs (the job was just turned on) */

/* The resume record's part (os.c). */
void bgwake_keep(int64_t out[BG_JOBS]);
void bgwake_restore(const int64_t in[BG_JOBS]);

/* Makes the backup if it is due (blocks for a second or so). */
void bgwake_backup(void);
/* Whether a job that needs Wi-Fi is due within BGWAKE_BATCH_S. */
bool bgwake_net_due(void);

/* Background wake (os.c): starts every job due within BGWAKE_BATCH_S; true if any started. */
bool bgwake_run_due(void);
bool bgwake_busy(void);       /* a job is still under way */
int32_t bgwake_wait_ms(void); /* until a job needs its tick, -1 for none */

#endif
