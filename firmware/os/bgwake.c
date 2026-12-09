/*
 * bgwake.c — background jobs on a schedule (bgwake.h). The jobs' own code stays in their
 * services (os/mail.c, os/wxwatch.c); this keeps when each last ran and starts them.
 */
#include "os/bgwake.h"

#include "hal.h"
#include "os/mail.h"
#include "os/net.h"
#include "os/os.h"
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
    return s_last[j] ? s_last[j] + iv : hal_rtc_get(); /* never run: due now */
}

int64_t bgwake_next(void)
{
    if (!net_enabled()) {
        return -1; /* Wi-Fi off: nothing could run */
    }
    int64_t best = -1;
    for (int j = 0; j < BG_JOBS; j++) {
        int64_t d = bgwake_due((bg_job_t)j);
        if (d >= 0 && (best < 0 || d < best)) {
            best = d;
        }
    }
    return best;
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

bool bgwake_run_due(void)
{
    int64_t now = hal_rtc_get();
    bool any = false;
    for (int j = 0; j < BG_JOBS; j++) {
        int64_t d = bgwake_due((bg_job_t)j);
        if (d < 0 || d > now + BGWAKE_BATCH_S) {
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
