/* test_store.c — file helpers (power-safe writes, line reader) and the settings store. */
#include <string.h>

#include "os/cfg.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);

    /* mkdirs, write, read back. */
    CHECK_EQ(fs_mkdirs(FS_DATA_DIR "/memos"), 0);
    CHECK_EQ(fs_mkdirs(FS_DATA_DIR "/memos"), 0); /* already there */
    CHECK_EQ(fs_write_file(FS_DATA_DIR "/a.txt", "one\r\ntwo\n\nthree", 15), 0);
    char buf[64];
    CHECK_EQ(fs_read_file(FS_DATA_DIR "/a.txt", buf, sizeof(buf)), 15);
    CHECK(!fs_exists(FS_DATA_DIR "/a.txt~")); /* temp file renamed away */
    CHECK_EQ(fs_read_file(FS_DATA_DIR "/a.txt", buf, 8), HAL_FS_ENOSPC);
    CHECK_EQ(fs_read_file(FS_DATA_DIR "/missing", buf, sizeof(buf)), HAL_FS_ENOENT);

    /* Line reader: CRLF, empty lines, last line without newline, cut long lines. */
    fs_reader_t r;
    CHECK_EQ(fs_reader_open(&r, FS_DATA_DIR "/a.txt"), 0);
    char line[4];
    CHECK_EQ(fs_reader_line(&r, line, sizeof(line)), 3);
    CHECK(!strcmp(line, "one"));
    CHECK_EQ(fs_reader_line(&r, line, sizeof(line)), 3);
    CHECK_EQ(fs_reader_line(&r, line, sizeof(line)), 0);
    CHECK_EQ(fs_reader_line(&r, line, sizeof(line)), 3); /* "three" cut to "thr" */
    CHECK(!strcmp(line, "thr"));
    CHECK_EQ(fs_reader_line(&r, line, sizeof(line)), -1);
    fs_reader_close(&r);

    /* An aborted write leaves the old file alone. */
    fs_writer_t w;
    CHECK_EQ(fs_writer_open(&w, FS_DATA_DIR "/a.txt"), 0);
    fs_writer_puts(&w, "half-written");
    fs_writer_abort(&w);
    CHECK_EQ(fs_read_file(FS_DATA_DIR "/a.txt", buf, sizeof(buf)), 15);
    CHECK(!fs_exists(FS_DATA_DIR "/a.txt~"));

    /* Large writes cross the writer's buffer. */
    CHECK_EQ(fs_writer_open(&w, "/flash/big"), 0);
    for (int i = 0; i < 1000; i++) {
        fs_writer_printf(&w, "%03d\n", i);
    }
    CHECK_EQ(fs_writer_commit(&w), 0);
    hal_fs_entry_t st;
    CHECK_EQ(hal_fs_stat("/flash/big", &st), 0);
    CHECK_EQ(st.size, 4000);

    /* Directory listing. */
    int dh = hal_fs_dir_open(FS_DATA_DIR);
    CHECK(dh >= 0);
    hal_fs_entry_t e;
    int files = 0, dirs = 0;
    while (hal_fs_dir_read(dh, &e) == 1) {
        if (e.is_dir) {
            dirs++;
        } else {
            files++;
        }
    }
    hal_fs_dir_close(dh);
    CHECK_EQ(files, 1);
    CHECK_EQ(dirs, 1);

    /* Paths off the volumes are refused. */
    CHECK_EQ(hal_fs_open("/etc/passwd", HAL_FS_READ), HAL_FS_EINVAL);
    CHECK_EQ(hal_fs_open("/flash/../x", HAL_FS_READ), HAL_FS_EINVAL);

    /* Settings: defaults, set/get, save, reload, unknown keys kept. */
    cfg_load();
    CHECK_EQ(cfg_get_int("x", 5), 5);
    CHECK(!cfg_dirty());
    CHECK(cfg_set_int("clock.alarm", 450));
    CHECK(cfg_set_bool("display.color", true));
    CHECK(cfg_set_str("owner", "Pat \"Q\" Doe"));
    CHECK(!cfg_set_str("long", "0123456789012345678901234567890123456789x"));
    CHECK(cfg_dirty());
    /* Forgetting every setting whose name starts so (Settings > Reset). */
    CHECK(cfg_set_int("gone.a", 1) && cfg_set_int("gone.b", 2) && cfg_set_int("gonzo", 3));
    cfg_forget("gone.");
    CHECK_EQ(cfg_get_int("gone.a", -1), -1);
    CHECK_EQ(cfg_get_int("gone.b", -1), -1);
    CHECK_EQ(cfg_get_int("gonzo", -1), 3);
    cfg_forget("gonzo");
    CHECK_EQ(cfg_get_int("clock.alarm", 0), 450);
    CHECK_EQ(cfg_save(), 0);
    CHECK(!cfg_dirty());
    CHECK(cfg_set_int("clock.alarm", 450)); /* unchanged: stays clean */
    CHECK(!cfg_dirty());

    cfg_clear();
    CHECK_EQ(cfg_get_int("clock.alarm", 0), 0);
    cfg_load();
    CHECK_EQ(cfg_get_int("clock.alarm", 0), 450);
    CHECK(cfg_get_bool("display.color", false));
    CHECK(!strcmp(cfg_get_str("owner", ""), "Pat \"Q\" Doe"));
    CHECK(!strcmp(cfg_get_str("clock.alarm", "def"), "def")); /* wrong type -> default */

    /* A corrupt file keeps what was read before the error. */
    const char *bad = "{\"a\": 1, \"b\": oops, \"c\": 3}";
    CHECK_EQ(fs_write_file(FS_SETTINGS, bad, (int)strlen(bad)), 0);
    cfg_load();
    CHECK_EQ(cfg_get_int("a", 0), 1);
    CHECK_EQ(cfg_get_int("c", 0), 0);

    /* The store fills up gracefully. */
    cfg_clear();
    char k[16];
    for (int i = 0; i < CFG_MAX_KEYS; i++) {
        snprintf(k, sizeof(k), "k%d", i);
        CHECK(cfg_set_int(k, i));
    }
    CHECK(!cfg_set_int("one.more", 1));

    /* The card folder exists, so /sd works; without it /sd reports no volume. */
    CHECK(hal_fs_mounted("/sd"));
    CHECK_EQ(fs_write_file("/sd/x", "1", 1), 0);
    CHECK_EQ(hal_fs_remove("/sd/x"), 0);
    CHECK_EQ(hal_fs_remove("/sd"), HAL_FS_EINVAL);
    char cmd[1100];
    snprintf(cmd, sizeof(cmd), "rm -r '%s/sd'", argc > 1 ? argv[1] : "unit-data");
    CHECK_EQ(system(cmd), 0); /* card removed */
    CHECK(!hal_fs_mounted("/sd"));
    CHECK_EQ(hal_fs_open("/sd/x", HAL_FS_READ), HAL_FS_ENOVOL);

    TEST_MAIN_END();
}
