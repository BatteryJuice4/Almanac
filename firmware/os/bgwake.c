/*
 * bgwake.c — background jobs on a schedule (bgwake.h). The jobs' own code stays in their
 * services (os/mail.c, os/wxwatch.c); this keeps when each last ran and starts them.
 */
#include "os/bgwake.h"

#include "hal.h"
#include "os/backup.h"
#include "os/mail.h"
#include "os/net.h"
#include "os/os.h"
#include "os/remind.h"
#include "os/wxwatch.h"

#define TAG "bgwake"

static int64_t s_last[BG_JOBS]; /* RTC seconds of the last attempt; 0 = never */

int32_t bgwake_interval(bg_job_t j)
{
    switch (j) {
    case BG_MAIL:
        return mail_auto_minutes() * 60;
    case BG_WEATHER:
        return wxwatch_enabled() && wxwatch_available() ? WXWATCH_EVERY_S : 0;
    case BG_BACKUP:
        return backup_enabled() ? 24 * 3600 : 0;
    default:
        return 0;
    }
}

int64_t bgwake_due(bg_job_t j)
{
    int32_t iv = bgwake_interval(j);
    if (iv <= 0) {
        return -1;
    }
    if (j == BG_BACKUP) { /* at an hour of the night, whenever the last one was */
        if (!s_last[j]) {
            s_last[j] = hal_rtc_get();
        }
        return backup_due_after(s_last[j]);
    }
    return s_last[j] ? s_last[j] + iv : hal_rtc_get(); /* never run: due now */
}

int64_t bgwake_next(void)
{
    int64_t best = -1;
    for (int j = 0; j < BG_JOBS; j++) {
        if (j != BG_BACKUP && !net_enabled()) {
            continue; /* Wi-Fi off: it could not run */
        }
        int64_t d = bgwake_due((bg_job_t)j);
        if (d >= 0 && (best < 0 || d < best)) {
            best = d;
        }
    }
    int64_t apps = remind_bg_next(); /* card apps' background runs */
    return apps >= 0 && (best < 0 || apps < best) ? apps : best;
}

void bgwake_ran(bg_job_t j)
{
    s_last[j] = hal_rtc_get();
}

void bgwake_retry(bg_job_t j, int32_t secs)
{
    int32_t iv = bgwake_interval(j);
    if (iv > 0) {
        s_last[j] = hal_rtc_get() - iv + (secs < iv ? secs : iv);
    }
}

void bgwake_soon(bg_job_t j, int32_t secs)
{
    bgwake_retry(j, secs);
}

void bgwake_keep(int64_t out[BG_JOBS])
{
    for (int j = 0; j < BG_JOBS; j++) {
        out[j] = s_last[j];
    }
}

void bgwake_restore(const int64_t in[BG_JOBS])
{
    for (int j = 0; j < BG_JOBS; j++) {
        s_last[j] = in[j];
    }
}

void bgwake_backup(void)
{
    int64_t d = bgwake_due(BG_BACKUP);
    if (d >= 0 && d <= hal_rtc_get()) {
        bgwake_ran(BG_BACKUP); /* a failed one (no card) waits for the next night too */
        backup_make(NULL);
    }
}

bool bgwake_net_due(void)
{
    if (remind_bg_net_due()) {
        return true; /* a card app that uses the network */
    }
    for (int j = 0; j < BG_JOBS && net_enabled(); j++) {
        int64_t d = j == BG_BACKUP ? -1 : bgwake_due((bg_job_t)j);
        if (d >= 0 && d <= hal_rtc_get() + BGWAKE_BATCH_S) {
            return true;
        }
    }
    return false;
}

bool bgwake_run_due(void)
{
    int64_t now = hal_rtc_get();
    bool any = false;
    for (int j = 0; j < BG_JOBS; j++) {
        int64_t d = bgwake_due((bg_job_t)j);
        if (j == BG_BACKUP || d < 0 || d > now + BGWAKE_BATCH_S) {
            continue;
        }
        bool ok = j == BG_MAIL ? mail_check(-1, false) : wxwatch_check_now();
        LOG_I(TAG, "%s: %s", j == BG_MAIL ? "mail" : "weather alerts", ok ? "checking" : "can't");
        if (!ok) {
            bgwake_retry((bg_job_t)j, BGWAKE_RETRY_S);
        }
        any = any || ok;
    }
    return any;
}

bool bgwake_busy(void)
{
    return mail_busy() || wxwatch_busy();
}

int32_t bgwake_wait_ms(void)
{
    int32_t a = mail_wait_ms(), b = wxwatch_wait_ms();
    return a < 0 ? b : b < 0 ? a : (a < b ? a : b);
}
