/* test_seal.c — encrypted private records (os/seal.h): base64, values, the key file with
 * the password, the recovery code and a finger, and sealed values through vtext. */
#include <string.h>

#include "os/fs.h"
#include "os/seal.h"
#include "os/vtext.h"
#include "test.h"
#include "test_data.h"

#define PATH "/flash/t.vcf"

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    hal_fs_mkdir("/sd/PDA");

    /* base64 against RFC 4648's examples */
    char b[32];
    uint8_t d[32];
    seal_b64_encode((const uint8_t *)"foobar", 6, b, sizeof(b));
    CHECK(!strcmp(b, "Zm9vYmFy"));
    seal_b64_encode((const uint8_t *)"fooba", 5, b, sizeof(b));
    CHECK(!strcmp(b, "Zm9vYmE="));
    CHECK_EQ(seal_b64_decode("Zm9vYg==", 8, d, sizeof(d)), 4);
    CHECK(!memcmp(d, "foob", 4));
    CHECK_EQ(seal_b64_decode("Zm9v!", 5, d, sizeof(d)), -1);

    /* No key: nothing seals or opens. */
    char out[SEAL_GROW(64)], back[64];
    CHECK(!seal_enabled() && !seal_ready());
    CHECK(!seal_text("FN", "Ann", 3, out, sizeof(out)));

    /* Turning it on: a key, a code of 24 letters. */
    char code[SEAL_CODE_LEN + 1], shown[40];
    unsigned g = seal_generation();
    CHECK(seal_enable("hunter2", code));
    CHECK(seal_enabled() && seal_ready() && seal_generation() != g);
    CHECK_EQ((int)strlen(code), SEAL_CODE_LEN);
    CHECK(!strpbrk(code, "IO01"));
    seal_format_code(code, shown, sizeof(shown));
    CHECK_EQ((int)strlen(shown), 29);
    CHECK(shown[4] == '-' && shown[24] == '-');
    CHECK(fs_exists(SEAL_KEY_FILE) && fs_exists(SEAL_KEY_COPY));

    /* Values: sealed, opened, tied to their property's name, each IV new. */
    CHECK(seal_text("FN", "Ann Smith", 9, out, sizeof(out)));
    CHECK(seal_is_sealed(out));
    CHECK(!strstr(out, "Ann"));
    CHECK_EQ(seal_open("FN", out, back, sizeof(back)), 9);
    CHECK(!strcmp(back, "Ann Smith"));
    CHECK_EQ(seal_open("NOTE", out, back, sizeof(back)), -1);
    CHECK(back[0] == '\0');
    char out2[SEAL_GROW(64)];
    CHECK(seal_text("FN", "Ann Smith", 9, out2, sizeof(out2)));
    CHECK(strcmp(out, out2) != 0);
    char damaged[sizeof(out)];
    strcpy(damaged, out);
    damaged[SEAL_MARK_LEN + 20] ^= 1;
    CHECK_EQ(seal_open("FN", damaged, back, sizeof(back)), -1);
    char inplace[sizeof(out)];
    strcpy(inplace, out);
    CHECK_EQ(seal_open_in_place("FN", inplace), 1);
    CHECK(!strcmp(inplace, "Ann Smith"));
    strcpy(inplace, "plain");
    CHECK_EQ(seal_open_in_place("FN", inplace), 0);
    CHECK(seal_text("X", "", 0, out2, sizeof(out2)));
    CHECK_EQ(seal_open("X", out2, back, sizeof(back)), 0);
    CHECK(!seal_text("FN", "Ann Smith", 9, out2, SEAL_GROW(9) - 1)); /* no room */

    /* Locked: values stay shut; the password, the code and a finger open them. */
    seal_forget();
    CHECK(!seal_ready());
    CHECK_EQ(seal_open("FN", out, back, sizeof(back)), -1);
    strcpy(inplace, out);
    CHECK_EQ(seal_open_in_place("FN", inplace), -1);
    CHECK(inplace[0] == '\0');
    CHECK(!seal_unlock_password("hunter3"));
    CHECK(seal_unlock_password("hunter2"));
    CHECK_EQ(seal_open("FN", out, back, sizeof(back)), 9);
    /* Held (Desktop's syncs): shut while held, open again after, the key kept. */
    unsigned gen = seal_generation();
    seal_hold(true);
    CHECK(!seal_ready() && seal_generation() != gen);
    CHECK_EQ(seal_open("FN", out, back, sizeof(back)), -1);
    CHECK(!seal_text("FN", "Ann", 3, out2, sizeof(out2)));
    seal_hold(false);
    CHECK(seal_ready());
    CHECK_EQ(seal_open("FN", out, back, sizeof(back)), 9);
    seal_forget();
    char typed[40];
    strcpy(typed, shown);
    for (char *p = typed; *p; p++) {
        if (*p >= 'A' && *p <= 'Z') {
            *p = (char)(*p - 'A' + 'a'); /* typed in small letters, dashes and all */
        }
    }
    CHECK(!seal_unlock_code("ABCD"));
    CHECK(seal_unlock_code(typed));
    CHECK_EQ(seal_open("FN", out, back, sizeof(back)), 9);

    /* A new password and a new code: the old ones stop working, the records don't change. */
    CHECK(seal_rewrap_password("correct horse"));
    char code2[SEAL_CODE_LEN + 1];
    CHECK(seal_new_code(code2));
    seal_forget();
    CHECK(!seal_unlock_password("hunter2"));
    CHECK(!seal_unlock_code(code));
    CHECK(seal_unlock_code(code2));
    seal_forget();
    CHECK(seal_unlock_password("correct horse"));

    /* A finger: its reader's key opens the copy made for it, and nothing else does. */
    uint8_t fkey[32], other[32];
    memset(fkey, 7, sizeof(fkey));
    memset(other, 8, sizeof(other));
    seal_finger_paired(fkey);
    CHECK(seal_has_finger());
    seal_forget();
    CHECK(!seal_unlock_finger(other));
    CHECK(seal_unlock_finger(fkey));

    /* The card's copy gone: the copy in flash still opens it. */
    hal_fs_remove(SEAL_KEY_FILE);
    seal_forget();
    CHECK(seal_unlock_password("correct horse"));

    /* vtext: a private record's values sealed, its structure open; read back with the key
     * opened, without it shut (and marked). */
    fs_writer_t w;
    CHECK_EQ(fs_writer_open(&w, PATH), 0);
    vt_put_raw(&w, "BEGIN", "VCARD");
    vt_seal_record(true);
    vt_put_raw(&w, "UID", "abc-1");
    vt_put_text(&w, "FN", "Ann Smith, Jr.");
    vt_put_text(&w, "TEL;TYPE=CELL", "555 0100");
    vt_put_raw(&w, "CLASS", "PRIVATE");
    vt_put_text(&w, "NOTE", "");
    vt_seal_record(false);
    vt_put_text(&w, "X-AFTER", "open");
    vt_put_raw(&w, "END", "VCARD");
    CHECK_EQ(fs_writer_commit(&w), 0);
    char text[2048];
    int n = fs_read_file(PATH, text, sizeof(text) - 1);
    CHECK(n > 0);
    text[n] = '\0';
    CHECK(strstr(text, "UID:abc-1\r\n") && strstr(text, "CLASS:PRIVATE\r\n"));
    CHECK(strstr(text, "FN:" SEAL_MARK) && strstr(text, "TEL;TYPE=CELL:" SEAL_MARK));
    CHECK(!strstr(text, "Ann") && !strstr(text, "555"));
    CHECK(strstr(text, "NOTE:\r\n") && strstr(text, "X-AFTER:open\r\n"));

    char line[512];
    vt_reader_t r;
    CHECK_EQ(vt_open(&r, PATH, line, sizeof(line)), 0);
    while (vt_next(&r) && strcmp(r.name, "FN")) {
    }
    CHECK(!strcmp(r.value, "Ann Smith\\, Jr.") && !r.sealed);
    CHECK(vt_next(&r) && !strcmp(r.value, "555 0100"));
    vt_close(&r);

    seal_forget();
    CHECK_EQ(vt_open(&r, PATH, line, sizeof(line)), 0);
    while (vt_next(&r) && strcmp(r.name, "FN")) {
    }
    CHECK(r.value[0] == '\0' && r.sealed);
    CHECK(vt_next(&r) && r.sealed);
    CHECK(vt_next(&r) && !strcmp(r.value, "PRIVATE") && !r.sealed);
    vt_close(&r);

    /* Off: the files go, and with them the key. */
    CHECK(seal_unlock_password("correct horse"));
    seal_disable();
    CHECK(!seal_enabled() && !seal_ready() && !seal_has_finger());
    TEST_MAIN_END();
}
