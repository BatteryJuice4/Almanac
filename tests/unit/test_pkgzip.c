/* test_pkgzip.c — one-file app packages (os/pkgzip.c, docs/store.md): the rules, installing,
 * replacing an installed copy, the hand-copied files' names, and failures that leave the
 * installed copy alone. Archives are written here (stored entries); deflated ones are
 * checked by tests/ui/pkgfile.txt with files from tools/mkpda.py. */
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/crc32.h"
#include "os/pkg.h"
#include "os/pkgzip.h"
#include "test.h"
#include "test_data.h"

static uint8_t s_work[PKGZIP_WORK_SIZE];
static const char *s_root = "unit-data";

typedef struct {
    const char *name, *data;
} file_t;

static void put16(FILE *f, unsigned v)
{
    fputc((int)(v & 0xFF), f);
    fputc((int)(v >> 8), f);
}

static void put32(FILE *f, uint32_t v)
{
    put16(f, v & 0xFFFF);
    put16(f, v >> 16);
}

/* A ZIP of stored entries at hal path `path` (under the test root). */
static void write_zip(const char *path, const file_t *files, int n)
{
    char real[512];
    snprintf(real, sizeof(real), "%s%s", s_root, path);
    FILE *f = fopen(real, "wb");
    CHECK(f != NULL);
    uint32_t offs[16], crcs[16];
    for (int i = 0; i < n; i++) {
        size_t len = strlen(files[i].data);
        offs[i] = (uint32_t)ftell(f);
        crcs[i] = crc32_update(0, files[i].data, (int)len);
        put32(f, 0x04034b50);
        put16(f, 10);
        put16(f, 0);
        put16(f, 0); /* stored */
        put32(f, 0);
        put32(f, crcs[i]);
        put32(f, (uint32_t)len);
        put32(f, (uint32_t)len);
        put16(f, (unsigned)strlen(files[i].name));
        put16(f, 0);
        fputs(files[i].name, f);
        fwrite(files[i].data, 1, len, f);
    }
    uint32_t dir = (uint32_t)ftell(f);
    for (int i = 0; i < n; i++) {
        size_t len = strlen(files[i].data);
        put32(f, 0x02014b50);
        put16(f, 20);
        put16(f, 10);
        put16(f, 0);
        put16(f, 0);
        put32(f, 0);
        put32(f, crcs[i]);
        put32(f, (uint32_t)len);
        put32(f, (uint32_t)len);
        put16(f, (unsigned)strlen(files[i].name));
        put16(f, 0);
        put16(f, 0);
        put16(f, 0);
        put16(f, 0);
        put32(f, 0);
        put32(f, offs[i]);
        fputs(files[i].name, f);
    }
    uint32_t end = (uint32_t)ftell(f);
    put32(f, 0x06054b50);
    put16(f, 0);
    put16(f, 0);
    put16(f, (unsigned)n);
    put16(f, (unsigned)n);
    put32(f, end - dir);
    put32(f, dir);
    put16(f, 0);
    fclose(f);
}

static bool has(const char *path, const char *text)
{
    char buf[256] = "";
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    int n = hal_fs_read(fd, buf, sizeof(buf) - 1);
    hal_fs_close(fd);
    buf[n > 0 ? n : 0] = '\0';
    return strstr(buf, text) != NULL;
}

static bool exists(const char *path)
{
    hal_fs_entry_t st;
    return hal_fs_stat(path, &st) == 0;
}

#define MANIFEST(v) "{\"name\": \"Hello\", \"version\": \"" v "\", \"api\": 1}"

static void test_names(void)
{
    char id[32];
    CHECK(pkgzip_id_of("tally.pda", id, sizeof(id)) && !strcmp(id, "tally"));
    CHECK(pkgzip_id_of("tally.1.2.pda", id, sizeof(id)) && !strcmp(id, "tally"));
    CHECK(pkgzip_id_of("my-app_2.pda", id, sizeof(id)) && !strcmp(id, "my-app_2"));
    CHECK(!pkgzip_id_of("tally.pda.failed", id, sizeof(id)));
    CHECK(!pkgzip_id_of(".pda", id, sizeof(id)));
    CHECK(!pkgzip_id_of("Tally.pda", id, sizeof(id))); /* ids are lower case */
    CHECK(!pkgzip_id_of("notes.txt", id, sizeof(id)));
}

static void test_install(void)
{
    hal_fs_mkdir("/sd/PDA");
    hal_fs_mkdir(PKG_DIR);
    const file_t v1[] = {{"manifest.json", MANIFEST("1.0")},
                         {"main.lua", "function start() end"},
                         {"data/words.txt", "one"}};
    write_zip("/sd/hello1.pda", v1, 3);
    unsigned bytes = 0, files = 0;
    CHECK_EQ(pkgzip_check("/sd/hello1.pda", s_work, sizeof(s_work), &bytes, &files), PKGZIP_OK);
    CHECK_EQ(files, 3u);
    CHECK_EQ(bytes, (unsigned)(strlen(v1[0].data) + strlen(v1[1].data) + 3));
    CHECK_EQ(pkgzip_install("/sd/hello1.pda", "hello", s_work, sizeof(s_work)), PKGZIP_OK);
    CHECK(has(PKG_DIR "/hello.pda/manifest.json", "1.0"));
    CHECK(has(PKG_DIR "/hello.pda/data/words.txt", "one"));
    CHECK(!exists(PKG_DIR "/.incoming"));

    /* a new version inside one top folder replaces it; the old files go */
    const file_t v2[] = {{"hello.pda/", ""},
                         {"hello.pda/manifest.json", MANIFEST("2.0")},
                         {"hello.pda/main.lua", "function start() end -- 2"}};
    write_zip("/sd/hello2.pda", v2, 3);
    CHECK_EQ(pkgzip_install("/sd/hello2.pda", "hello", s_work, sizeof(s_work)), PKGZIP_OK);
    CHECK(has(PKG_DIR "/hello.pda/manifest.json", "2.0"));
    CHECK(!exists(PKG_DIR "/hello.pda/data/words.txt"));
    CHECK(!exists(PKG_DIR "/.replaced"));
}

static void test_refused(void)
{
    /* each leaves version 2.0 installed */
    const file_t up[] = {{"manifest.json", MANIFEST("3.0")}, {"../evil.lua", "x"}};
    write_zip("/sd/bad1.pda", up, 2);
    CHECK_EQ(pkgzip_install("/sd/bad1.pda", "hello", s_work, sizeof(s_work)), PKGZIP_ENAME);
    const file_t dot[] = {{"manifest.json", MANIFEST("3.0")}, {"a/.hidden", "x"}};
    write_zip("/sd/bad2.pda", dot, 2);
    CHECK_EQ(pkgzip_check("/sd/bad2.pda", s_work, sizeof(s_work), NULL, NULL), PKGZIP_ENAME);
    const file_t abs_[] = {{"manifest.json", MANIFEST("3.0")}, {"/etc/x", "x"}};
    write_zip("/sd/bad3.pda", abs_, 2);
    CHECK_EQ(pkgzip_check("/sd/bad3.pda", s_work, sizeof(s_work), NULL, NULL), PKGZIP_ENAME);
    const file_t none[] = {{"main.lua", "x"}};
    write_zip("/sd/bad4.pda", none, 1);
    CHECK_EQ(pkgzip_install("/sd/bad4.pda", "hello", s_work, sizeof(s_work)), PKGZIP_EMANIFEST);
    const file_t badman[] = {{"manifest.json", "{not json"}, {"main.lua", "x"}};
    write_zip("/sd/bad5.pda", badman, 2);
    CHECK_EQ(pkgzip_install("/sd/bad5.pda", "hello", s_work, sizeof(s_work)), PKGZIP_EMANIFEST);
    CHECK_EQ(pkgzip_install("/sd/hello1.pda", "Bad Id", s_work, sizeof(s_work)), PKGZIP_EID);
    CHECK_EQ(pkgzip_install("/sd/missing.pda", "hello", s_work, sizeof(s_work)), PKGZIP_EOPEN);
    int fd = hal_fs_open("/sd/junk.pda", HAL_FS_WRITE);
    hal_fs_write(fd, "hello, not a zip", 16);
    hal_fs_close(fd);
    CHECK_EQ(pkgzip_check("/sd/junk.pda", s_work, sizeof(s_work), NULL, NULL), PKGZIP_EFORMAT);
    CHECK(has(PKG_DIR "/hello.pda/manifest.json", "2.0"));
    CHECK(!exists(PKG_DIR "/.incoming"));
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    if (argc > 1) {
        s_root = argv[1];
    }
    test_names();
    test_install();
    test_refused();
    TEST_MAIN_END();
}
