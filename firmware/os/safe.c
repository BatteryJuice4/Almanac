/*
 * safe.c — safe mode (safe.h).
 */
#include "os/safe.h"

#include <stdio.h>
#include <stdlib.h>

#include "hal.h"
#include "os/evt.h"
#include "os/fs.h"

#define TAG "safe"

#define ASK_FILE      "/flash/safe.txt"     /* "next": the next start is in safe mode */
#define STARTING_FILE "/flash/starting.txt" /* how many starts in a row haven't settled */
#define CRASHES       2                     /* that many: safe mode */

static safe_why_t s_why;
static bool s_settled;

/* The count in STARTING_FILE (0 when there is none). */
static int starts_unsettled(void)
{
    char buf[16];
    int n = fs_read_file(STARTING_FILE, buf, sizeof(buf) - 1);
    if (n <= 0) {
        return 0;
    }
    buf[n] = '\0';
    return atoi(buf);
}

static void set_unsettled(int n)
{
    if (n <= 0) {
        hal_fs_remove(STARTING_FILE);
        return;
    }
    char buf[16];
    int len = snprintf(buf, sizeof(buf), "%d\n", n);
    fs_write_file(STARTING_FILE, buf, len);
}

/* The Up button held now, or within BUTTON_WAIT of the start (the button parts post what
 * they find held on their first look, which may come a little after this). */
static bool up_held(void)
{
    for (int waited = 0;; waited += 10) {
        if (evt_keys_held() & (1u << KEY_UP)) {
            return true;
        }
        if (waited >= hal_keys_settle_ms()) {
            return false;
        }
        hal_delay_us(10000);
    }
}

void safe_cold_start(void)
{
    s_settled = false;
    int unsettled = starts_unsettled();
    char ask[8] = {0};
    bool asked = fs_read_file(ASK_FILE, ask, sizeof(ask) - 1) > 0;
    if (asked) {
        hal_fs_remove(ASK_FILE);
    }
    if (up_held()) {
        s_why = SAFE_BUTTON;
    } else if (asked) {
        s_why = SAFE_ASKED;
    } else if (unsettled >= CRASHES) {
        s_why = SAFE_CRASHES;
    } else {
        s_why = SAFE_OFF;
    }
    /* In safe mode the count starts again: one more bad start in it doesn't loop. */
    set_unsettled(s_why == SAFE_CRASHES ? 1 : unsettled + 1);
    if (s_why != SAFE_OFF) {
        LOG_W(TAG, "starting in safe mode (%s)",
              s_why == SAFE_BUTTON  ? "the Up button was held"
              : s_why == SAFE_ASKED ? "asked for in Settings"
                                    : "the last starts ended too soon");
    }
}

void safe_restore(bool on)
{
    s_why = on ? (s_why != SAFE_OFF ? s_why : SAFE_ASKED) : SAFE_OFF;
    s_settled = true; /* waking from off is not a start that can crash at start */
}

bool safe_on(void)
{
    return s_why != SAFE_OFF;
}

safe_why_t safe_why(void)
{
    return s_why;
}

const char *safe_message(void)
{
    switch (s_why) {
    case SAFE_BUTTON:
        return "Safe mode: the Up button was held at the start. Card apps, their background "
               "runs and reminders are off until the Almanac restarts.";
    case SAFE_ASKED:
        return "Safe mode: card apps, their background runs and reminders are off until the "
               "Almanac restarts. Delete an app that causes trouble from the launcher.";
    case SAFE_CRASHES:
        return "The Almanac stopped twice while starting, so it started in safe mode: card "
               "apps, their background runs and reminders are off until it restarts. Delete "
               "one you added lately from the launcher.";
    default:
        return NULL;
    }
}

void safe_tick(void)
{
    if (!s_settled && hal_time_ms() >= SAFE_SETTLED_MS) {
        s_settled = true;
        set_unsettled(0);
    }
}

void safe_clean_stop(void)
{
    if (!s_settled) {
        s_settled = true;
        set_unsettled(0);
    }
}

void safe_restart(bool on)
{
    if (on) {
        fs_write_file(ASK_FILE, "next\n", 5);
    }
    safe_clean_stop();
    hal_restart();
}
