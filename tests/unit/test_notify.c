/* test_notify.c — the notification list (os/notify.c): newest first, at most NOTIFY_MAX
 * (the oldest dropped), seen marks, removing one, an app's notifications going when it
 * opens, the file /flash/notify.json read back (JSON escapes, a damaged file), and the
 * clearing rule (system-wide on by default; off: each app's own choice), kept in
 * /flash/notifyset.json. */
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/fs.h"
#include "os/notify.h"
#include "test.h"
#include "test_data.h"

static void test_list(void)
{
    hal_fs_remove(NOTIFY_FILE);
    notify_init();
    CHECK_EQ(notify_count(), 0);
    char t[16];
    for (int i = 1; i <= NOTIFY_MAX + 3; i++) {
        snprintf(t, sizeof(t), "n%d", i);
        notify_post(i % 2 ? "mesh" : "mail", t, "line one\nline two");
    }
    CHECK_EQ(notify_count(), NOTIFY_MAX);
    CHECK(!strcmp(notify_get(0)->title, "n35") && !strcmp(notify_get(NOTIFY_MAX - 1)->title, "n4"));
    CHECK(!strcmp(notify_get(0)->text, "line one line two")); /* one line */
    CHECK_EQ(notify_unseen(), NOTIFY_MAX);
    notify_seen();
    CHECK_EQ(notify_unseen(), 0);
    notify_post("clock", "Missed \"alarm\"", "Daily alarm at 7:00 am");
    CHECK_EQ(notify_unseen(), 1);
    notify_clear_app("mesh");
    CHECK_EQ(notify_count(), 16); /* 15 from Mail (the alarm pushed n4 out) and the alarm */
    notify_remove(0);
    CHECK(!strcmp(notify_get(0)->app, "mail"));
    CHECK(notify_get(15) == NULL && notify_get(-1) == NULL);

    notify_post("clock", "Missed \"alarm\"", "at 7:00");
    notify_init(); /* as after turning off */
    CHECK_EQ(notify_count(), 16);
    CHECK(!strcmp(notify_get(0)->title, "Missed \"alarm\"") && !notify_get(0)->seen);
    CHECK(notify_get(1)->seen);
    notify_clear();
    notify_init();
    CHECK_EQ(notify_count(), 0);
}

static void test_damaged(void)
{
    const char *text = "{\"notifications\":[{\"when\":5,\"app\":\"mesh\",\"title\":\"Hi\","
                       "\"text\":\"there\"},{\"title\":";
    CHECK_EQ(fs_write_file(NOTIFY_FILE, text, (int)strlen(text)), 0);
    notify_init();
    CHECK_EQ(notify_count(), 1);
    CHECK(!strcmp(notify_get(0)->title, "Hi") && notify_get(0)->when == 5);
}

static void test_clearing(void)
{
    hal_fs_remove(NOTIFY_SET_FILE);
    notify_init();
    CHECK(notify_clear_on_open() && notify_clears("mesh") && !notify_app_clears("mesh"));
    notify_set_clear_on_open(false);
    CHECK(!notify_clears("mesh"));
    notify_set_app_clears("mesh", true);
    notify_set_app_clears("mail", true);
    notify_set_app_clears("mesh", true); /* once */
    CHECK(notify_clears("mesh") && notify_clears("mail") && !notify_clears("clock"));
    notify_set_app_clears("mail", false);
    notify_init(); /* read back */
    CHECK(!notify_clear_on_open() && notify_clears("mesh") && !notify_clears("mail"));
    notify_set_clear_on_open(true); /* overrides each app's choice */
    CHECK(notify_clears("clock") && notify_app_clears("mesh"));
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_list();
    test_damaged();
    test_clearing();
    TEST_MAIN_END();
}
