/* test_fwimg.c — firmware update files (os/fwimg.c, docs/firmware-update.md), made by
 * tools/mkfwu.py in tests/data/update: a good header and its image, the signature checked
 * (a byte changed, another key's file, no key), files that aren't update files. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "os/fwimg.h"
#include "os/sha512.h"
#include "test.h"

static uint8_t s_file[16384];

static int load(const char *name)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/tests/data/update/%s", PDA_TEST_ROOT, name);
    FILE *f = fopen(path, "rb");
    if (!f) {
        return -1;
    }
    int n = (int)fread(s_file, 1, sizeof(s_file), f);
    fclose(f);
    return n;
}

static bool test_key(uint8_t key[32])
{
    char path[600], hex[80] = "";
    snprintf(path, sizeof(path), "%s/tests/data/update/test.pub", PDA_TEST_ROOT);
    FILE *f = fopen(path, "r");
    if (!f || !fgets(hex, sizeof(hex), f)) {
        return false;
    }
    fclose(f);
    for (int i = 0; i < 32; i++) {
        unsigned v;
        if (sscanf(hex + 2 * i, "%2x", &v) != 1) {
            return false;
        }
        key[i] = (uint8_t)v;
    }
    return true;
}

static void test_good(const uint8_t *key)
{
    fwimg_manifest_t m;
    int n = load("v101/sim-101.fwu");
    CHECK(n > FWIMG_FIXED);
    int head = fwimg_head_len(s_file);
    CHECK(head > FWIMG_FIXED && head < n);
    CHECK(fwimg_check(s_file, head, key, &m) == FWIMG_OK);
    CHECK(!strcmp(m.device, "sim"));
    CHECK(!strcmp(m.version, "1.1"));
    CHECK(m.build == 101);
    CHECK(!strcmp(m.file, "sim-101.fwu"));
    CHECK(!strcmp(m.date, "2026-12-17"));
    CHECK(strstr(m.notes, "Wi-Fi") != NULL);
    CHECK(m.size == (uint32_t)(n - head));
    uint8_t sum[64];
    sha512(s_file + head, m.size, sum);
    CHECK(!memcmp(sum, m.sha512, 64));

    /* the .fwh beside it is the same header */
    static uint8_t fwu_head[FWIMG_HEAD_MAX];
    memcpy(fwu_head, s_file, (size_t)head);
    CHECK(load("v101/sim.fwh") == head);
    CHECK(!memcmp(fwu_head, s_file, (size_t)head));
}

static void test_refused(const uint8_t *key)
{
    fwimg_manifest_t m;
    int n = load("v101/sim.fwh");
    CHECK(fwimg_check(s_file, n, NULL, &m) == FWIMG_E_NOKEY);
    CHECK(fwimg_check(s_file, n - 1, key, &m) == FWIMG_E_FORMAT); /* cut short */
    s_file[n - 3] ^= 1;                                          /* the manifest changed */
    CHECK(fwimg_check(s_file, n, key, &m) == FWIMG_E_SIGNATURE);
    s_file[n - 3] ^= 1;
    s_file[20] ^= 1; /* the signature changed */
    CHECK(fwimg_check(s_file, n, key, &m) == FWIMG_E_SIGNATURE);
    s_file[20] ^= 1;
    CHECK(fwimg_check(s_file, n, key, &m) == FWIMG_OK);

    n = load("other/sim-666.fwu"); /* another key's */
    CHECK(fwimg_check(s_file, fwimg_head_len(s_file), key, &m) == FWIMG_E_SIGNATURE);

    memcpy(s_file, "AFWX", 4);
    CHECK(fwimg_head_len(s_file) == -1);
    static const uint8_t huge[8] = {'A', 'F', 'W', 'U', 0xFF, 0xFF, 0, 0};
    CHECK(fwimg_head_len(huge) == -1);
    static const uint8_t empty[8] = {'A', 'F', 'W', 'U', 0, 0, 0, 0};
    CHECK(fwimg_head_len(empty) == -1);
}

int main(void)
{
    uint8_t key[32];
    CHECK(test_key(key));
    test_good(key);
    test_refused(key);
    TEST_MAIN_END();
}
