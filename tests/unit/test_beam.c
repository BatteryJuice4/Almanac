/* test_beam.c — the beam wire format (docs/beam.md). */
#include <string.h>

#include "hal.h"
#include "os/beam.h"
#include "os/beam_app.h"
#include "test.h"
#include "test_data.h"

static void put(const char *path, const char *text)
{
    int fd = hal_fs_open(path, HAL_FS_WRITE);
    CHECK(fd >= 0);
    hal_fs_write(fd, text, (int)strlen(text));
    hal_fs_close(fd);
}

static bool has(const char *path, const char *text)
{
    char b[256];
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return false;
    }
    int n = hal_fs_read(fd, b, sizeof(b) - 1);
    hal_fs_close(fd);
    b[n > 0 ? n : 0] = '\0';
    return strcmp(b, text) == 0;
}

/* Beaming an app (2026-12-09): the header, the body's rules, packing and unpacking. */
static void app_beams(void)
{
    static uint8_t buf[HAL_BT_BEAM_MAX];
    static char body[HAL_BT_BEAM_MAX];
    const char *b = "file: manifest.json 2\n{}\nfile: art/a b.txt 3\nabc\n";
    int n = beam_build_app(buf, sizeof(buf), "tiles", "Tiles", "1.1", "Sam", b, (int)strlen(b));
    const char *head = "PDA-BEAM 1\nkind: app\ntitle: Tiles\nid: tiles\nversion: 1.1\nfrom: Sam\n";
    CHECK(n > 0 && memcmp(buf, head, strlen(head)) == 0);
    beam_info_t in;
    CHECK(beam_parse(buf, n, &in));
    CHECK_EQ(in.kind, BEAM_APP);
    CHECK(strcmp(in.id, "tiles") == 0 && strcmp(in.version, "1.1") == 0);
    CHECK(beam_app_check(b, (int)strlen(b)));
    /* Refused: no manifest, a path going up or hidden, a length that lies, junk. */
    const char *bad[] = {
        "file: main.lua 2\nhi\n",
        "file: manifest.json 2\n{}\nfile: ../x 1\nx\n",
        "file: manifest.json 2\n{}\nfile: a/.x 1\nx\n",
        "file: manifest.json 2\n{}\nfile: /x 1\nx\n",
        "file: manifest.json 2\n{}\nfile: a//x 1\nx\n",
        "file: manifest.json 2\n{}\nfile: a/b/c/d/e 1\nx\n",
        "file: manifest.json 5\n{}\n",
        "file: manifest.json 2\n{}\nhello\n",
        "file: manifest.json x\n{}\n",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        if (beam_app_check(bad[i], (int)strlen(bad[i]))) {
            fprintf(stderr, "accepted bad body %zu\n", i);
            g_test_failures++;
        }
    }
    /* A package packed and unpacked comes out the same; hidden files stay behind. */
    hal_fs_mkdir("/sd/src.pda");
    hal_fs_mkdir("/sd/src.pda/art");
    put("/sd/src.pda/manifest.json", "{\"name\": \"T\"}");
    put("/sd/src.pda/main.lua", "print(1)\n");
    put("/sd/src.pda/art/pic.txt", "line\nline 2");
    put("/sd/src.pda/.hidden", "secret");
    n = beam_app_pack("/sd/src.pda", body, sizeof(body));
    CHECK(n > 0);
    CHECK(beam_app_check(body, n));
    CHECK(strstr(body, "secret") == NULL);
    CHECK(beam_app_unpack(body, n, "/sd/out.pda"));
    CHECK(has("/sd/out.pda/manifest.json", "{\"name\": \"T\"}"));
    CHECK(has("/sd/out.pda/main.lua", "print(1)\n"));
    CHECK(has("/sd/out.pda/art/pic.txt", "line\nline 2"));
    hal_fs_entry_t st;
    CHECK(hal_fs_stat("/sd/out.pda/.hidden", &st) != 0);
    CHECK_EQ(beam_app_pack("/sd/src.pda", body, 20), -1); /* too big for the room */
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    app_beams();
    static uint8_t buf[HAL_BT_BEAM_MAX];
    const char *memo = "Shopping list\nmilk, eggs\n";
    int n = beam_build(buf, sizeof(buf), BEAM_MEMO, "Shopping list", "Ray's\nPDA", memo,
                       (int)strlen(memo));
    CHECK(n > 0);
    const char *want = "PDA-BEAM 1\nkind: memo\ntitle: Shopping list\nfrom: Ray's PDA\n"
                       "length: 25\n\nShopping list\nmilk, eggs\n";
    CHECK_EQ(n, (int)strlen(want)); /* the newline in the name became a space */
    CHECK(memcmp(buf, want, (size_t)n) == 0);

    beam_info_t in;
    CHECK(beam_parse(buf, n, &in));
    CHECK_EQ(in.kind, BEAM_MEMO);
    CHECK(strcmp(in.title, "Shopping list") == 0);
    CHECK(strcmp(in.from, "Ray's PDA") == 0);
    CHECK_EQ(in.len, 25);
    CHECK(memcmp(in.body, memo, 25) == 0);

    /* Cut short, wrong magic, no blank line: refused. */
    CHECK(!beam_parse(buf, n - 1, &in));
    CHECK(!beam_parse((const uint8_t *)"PDA-BEAM 2\n\n", 12, &in));
    CHECK(!beam_parse((const uint8_t *)"PDA-BEAM 1\nkind: memo\n", 22, &in));

    /* A newer sender's extra keys are ignored; an unknown kind parses as BEAM_KINDS. */
    const char *v2 = "PDA-BEAM 1\nkind: song\ntitle: x\ncolor: red\nlength: 2\n\nhi";
    CHECK(beam_parse((const uint8_t *)v2, (int)strlen(v2), &in));
    CHECK_EQ(in.kind, BEAM_KINDS);
    CHECK_EQ(in.len, 2);

    /* Too big for the buffer. */
    CHECK_EQ(beam_build(buf, 64, BEAM_MEMO, "t", "f", memo, 60), -1);

    TEST_MAIN_END();
}
