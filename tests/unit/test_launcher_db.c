/* test_launcher_db.c — the launcher's categories file (apps/launcher/launcher_db.h). */
#include <stdio.h>
#include <string.h>

#include "apps/launcher/launcher_db.h"
#include "os/fs.h"
#include "os/os.h"
#include "test.h"
#include "test_data.h"

static char s_buf[4096];

static const char *file_text(void)
{
    int n = fs_read_file(LAUNCHER_DB_FILE, s_buf, sizeof(s_buf));
    s_buf[n > 0 ? n : 0] = '\0';
    return s_buf;
}

static void put(const char *text)
{
    fs_mkdirs(FS_DATA_DIR);
    CHECK_EQ(fs_write_file(LAUNCHER_DB_FILE, text, (int)strlen(text)), 0);
}

static void reload(int extra)
{
    os_app_heap_release(0);
    CHECK(launcher_db_load(extra));
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);

    /* No file: empty, writable; nothing is written until something changes. */
    reload(10);
    CHECK(launcher_db_writable() && !launcher_db_dirty());
    CHECK_EQ(launcher_db_cat_count(), 0);
    CHECK_EQ(launcher_db_app_cat("memo"), LDB_UNFILED);

    /* Names: not empty, not too long, not All/Unfiled, not a repeat (any case). */
    CHECK(launcher_db_cat_check("", -1) && launcher_db_cat_check("   ", -1));
    CHECK(launcher_db_cat_check("all", -1) && launcher_db_cat_check("UNFILED", -1));
    CHECK(launcher_db_cat_check("abcdefghijklmnopqrstu", -1)); /* 21 characters */
    CHECK(!launcher_db_cat_check("abcdefghijklmnopqrst", -1));
    CHECK_EQ(launcher_db_cat_add("Games"), 0);
    CHECK_EQ(launcher_db_cat_add("Work"), 1);
    CHECK_EQ(launcher_db_cat_add("games"), -1);
    CHECK(launcher_db_cat_check("work", 1) == NULL); /* renaming Work to work is fine */
    CHECK(launcher_db_cat_check("Work", 0) != NULL);

    /* Apps in categories, first-listed times, saved and read back. */
    CHECK(launcher_db_set_app_cat("tiles", 0));
    CHECK(launcher_db_set_app_cat("memo", 1));
    CHECK(launcher_db_set_app_cat("calc", 1));
    CHECK(launcher_db_touch("tiles", 1795600000));
    CHECK(launcher_db_touch("tiles", 1795700000)); /* first time kept */
    CHECK(launcher_db_touch("units", 1795800000));
    CHECK(launcher_db_touch("hello", 0));          /* clock not set: nothing */
    CHECK(launcher_db_dirty());
    CHECK_EQ(launcher_db_save(), 0);
    CHECK(strstr(file_text(), "\"categories\": [\"Games\", \"Work\"]") != NULL);
    CHECK(strstr(s_buf, "\"tiles\": {\"category\": \"Games\", \"seen\":") != NULL);
    CHECK(strstr(s_buf, "\"hello\"") == NULL);
    reload(10);
    CHECK_EQ(launcher_db_cat_count(), 2);
    CHECK(!strcmp(launcher_db_cat_name(1), "Work"));
    CHECK_EQ(launcher_db_app_cat("tiles"), 0);
    CHECK_EQ(launcher_db_app_cat("calc"), 1);
    CHECK_EQ(launcher_db_app_seen("tiles"), 1795600000);
    CHECK_EQ(launcher_db_app_seen("units"), 1795800000);
    CHECK_EQ(launcher_db_app_cat("units"), LDB_UNFILED);

    /* Rename keeps the apps; delete makes them Unfiled and moves later categories up. */
    CHECK(launcher_db_cat_add("Tools") == 2 && launcher_db_set_app_cat("ir", 2));
    CHECK(launcher_db_cat_rename(0, "Play"));
    CHECK_EQ(launcher_db_app_cat("tiles"), 0);
    launcher_db_cat_remove(1);
    CHECK_EQ(launcher_db_app_cat("memo"), LDB_UNFILED);
    CHECK_EQ(launcher_db_app_cat("ir"), 1);
    CHECK(!strcmp(launcher_db_cat_name(1), "Tools"));
    launcher_db_forget("units");
    CHECK_EQ(launcher_db_app_seen("units"), 0);
    CHECK_EQ(launcher_db_save(), 0);
    reload(0);
    CHECK_EQ(launcher_db_cat_count(), 2);
    CHECK_EQ(launcher_db_app_cat("ir"), 1);
    CHECK(strstr(file_text(), "memo") == NULL); /* Unfiled and no time: not written */

    /* Hand-written: "apps" before "categories", unknown keys, an unknown category. */
    put("{\"apps\": {\"memo\": {\"category\": \"Work\", \"x\": [1, 2]}, "
        "\"clock\": {\"category\": \"Nowhere\"}, \"odd\": 5},\n"
        " \"version\": 2, \"categories\": [\"Work\", 7, \"All\", \"Home\"]}");
    reload(0);
    CHECK_EQ(launcher_db_cat_count(), 2); /* 7 and All left out */
    CHECK(!strcmp(launcher_db_cat_name(0), "Work") && !strcmp(launcher_db_cat_name(1), "Home"));
    CHECK_EQ(launcher_db_app_cat("memo"), 0);
    CHECK_EQ(launcher_db_app_cat("clock"), LDB_UNFILED);
    CHECK(launcher_db_writable());

    /* Room for apps beyond those in the file (`extra`), many of them. */
    reload(300);
    char name[16];
    for (int i = 0; i < 300; i++) {
        snprintf(name, sizeof(name), "app%03d", 299 - i);
        CHECK(launcher_db_set_app_cat(name, 1));
    }
    CHECK_EQ(launcher_db_app_cat("app000"), 1);
    CHECK_EQ(launcher_db_app_cat("app150"), 1);
    CHECK_EQ(launcher_db_app_cat("memo"), 0);

    /* A damaged file loads empty and is never overwritten. */
    put("{\"categories\": [\"Work\"");
    reload(10);
    CHECK(!launcher_db_writable());
    CHECK_EQ(launcher_db_cat_count(), 0);
    CHECK(launcher_db_save() < 0);
    CHECK(!strcmp(file_text(), "{\"categories\": [\"Work\""));

    return g_test_failures;
}
