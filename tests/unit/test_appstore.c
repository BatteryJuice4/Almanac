/* test_appstore.c — the app store's service (os/store.c, docs/store.md): addresses made
 * into sources' base URLs, key fingerprints (as `almanac-store` prints them), and the
 * saved sources in /flash/store.json, origins on the card in PDA/apps/.origins.json (and
 * moved there from flash, where they were before). */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/fs.h"
#include "os/store.h"
#include "test.h"
#include "test_data.h"

static void url_is(const char *typed, const char *want)
{
    char out[STORE_URL_MAX];
    bool ok = store_source_url(typed, out, sizeof(out));
    if (!want) {
        CHECK(!ok);
        return;
    }
    CHECK(ok);
    if (ok && strcmp(out, want) != 0) {
        fprintf(stderr, "%s -> %s, not %s\n", typed, out, want);
        CHECK(false);
    }
}

static void test_urls(void)
{
    url_is("www.test/store", "https://www.test/store/");
    url_is("  https://apps.example.org/  ", "https://apps.example.org/");
    url_is("http://plain.test/apps", "http://plain.test/apps/");
    url_is("github.com/someone/apps",
           "https://raw.githubusercontent.com/someone/apps/HEAD/almanac/");
    url_is("https://github.com/someone/apps/",
           "https://raw.githubusercontent.com/someone/apps/HEAD/almanac/");
    url_is("github.com/someone", NULL);
    url_is("github.com/a/b/c", NULL);
    url_is("ftp://x.test/", NULL);
    url_is("two words", NULL);
    url_is("", NULL);
}

static void test_fingerprint(void)
{
    /* the test source's key (tests/ui/store/v1/key.pub; tools/mkstoretest.sh) */
    uint8_t key[32];
    CHECK(store_hex32("2152f8d19b791d24453242e15f2eab6cb7cffa7b6a5ed30097960e069881db12", key));
    char fp[40];
    store_fingerprint(key, fp);
    CHECK(!strcmp(fp, "zcpc xfhk zdhk vmkd qzth mmcd rdwh zwph"));
}

static void test_saved(void)
{
    static char work[64 * 1024];
    CHECK(store_work_size() <= sizeof(work));
    hal_fs_remove("/flash/store.json");
    hal_fs_remove("/sd/PDA/apps/.origins.json");
    store_source_t out[STORE_SOURCES_MAX];
    CHECK_EQ(store_sources(out, STORE_SOURCES_MAX), 0); /* not begun: nothing */
    store_begin(work);
    CHECK_EQ(store_sources(out, STORE_SOURCES_MAX), 0);
    store_source_t a = {.name = "Apps \"one\"", .url = "https://a.test/"};
    store_source_t b = {.name = "B", .url = "https://b.test/"};
    for (int i = 0; i < 32; i++) {
        a.key[i] = (uint8_t)i;
        b.key[i] = (uint8_t)(0xFF - i);
    }
    CHECK(store_source_add(&a));
    CHECK(store_source_add(&b));
    snprintf(a.name, sizeof(a.name), "Renamed");
    CHECK(store_source_add(&a)); /* the same URL: replaced */
    store_set_origin("tiles", a.url);
    store_set_origin("units", b.url);
    store_set_origin("tiles", b.url);
    store_end();
    /* the origins on the card, not on flash */
    char text[1024];
    CHECK(fs_read_file("/sd/PDA/apps/.origins.json", text, sizeof(text)) > 0);
    CHECK(strstr(text, "\"tiles\": \"https://b.test/\"") != NULL);
    CHECK(fs_read_file("/flash/store.json", text, sizeof(text)) > 0);
    CHECK(strstr(text, "tiles") == NULL);

    store_begin(work); /* read back from the file */
    CHECK_EQ(store_sources(out, STORE_SOURCES_MAX), 2);
    CHECK(!strcmp(out[0].name, "Renamed") && !memcmp(out[0].key, a.key, 32));
    CHECK(!strcmp(out[1].url, "https://b.test/") && !memcmp(out[1].key, b.key, 32));
    char url[STORE_URL_MAX];
    CHECK(store_origin("tiles", url, sizeof(url)) && !strcmp(url, "https://b.test/"));
    CHECK(store_origin("units", url, sizeof(url)) && !strcmp(url, "https://b.test/"));
    CHECK(!store_origin("tally", url, sizeof(url)));
    store_set_origin("units", NULL);
    CHECK(!store_origin("units", url, sizeof(url)));
    CHECK(store_source_remove("https://a.test/"));
    CHECK(!store_source_remove("https://a.test/"));
    CHECK_EQ(store_sources(out, STORE_SOURCES_MAX), 1);
    for (int i = 0; i < STORE_SOURCES_MAX - 1; i++) {
        store_source_t c = {.name = "C"};
        snprintf(c.url, sizeof(c.url), "https://c%d.test/", i);
        CHECK(store_source_add(&c));
    }
    store_source_t d = {.name = "D", .url = "https://d.test/"};
    CHECK(!store_source_add(&d)); /* eight at most */
    store_end();
}

/* A device from before the card file: its origins are read from flash, and moved to the
 * card at the next save. */
static int put(const char *path, const char *text)
{
    fs_mkdirs("/sd/PDA/apps");
    return fs_write_file(path, text, (int)strlen(text));
}

static void test_moved(void)
{
    static char work[64 * 1024];
    hal_fs_remove("/sd/PDA/apps/.origins.json");
    CHECK(put("/flash/store.json",
                        "{\"sources\": [{\"name\": \"A\", \"url\": \"https://a.test/\", \"key\": "
                        "\"0000000000000000000000000000000000000000000000000000000000000000\"}],\n"
                        " \"origins\": {\"tiles\": \"https://a.test/\"}}\n") >= 0);
    store_begin(work);
    char url[STORE_URL_MAX];
    CHECK(store_origin("tiles", url, sizeof(url)) && !strcmp(url, "https://a.test/"));
    store_source_t b = {.name = "B", .url = "https://b.test/"};
    CHECK(store_source_add(&b));
    char text[1024];
    CHECK(fs_read_file("/sd/PDA/apps/.origins.json", text, sizeof(text)) > 0);
    CHECK(strstr(text, "\"tiles\": \"https://a.test/\"") != NULL);
    CHECK(store_origin("tiles", url, sizeof(url)) && !strcmp(url, "https://a.test/"));
    /* the card's file wins once it is there, even empty */
    CHECK(put("/sd/PDA/apps/.origins.json", "{\"origins\": {}}\n") >= 0);
    CHECK(!store_origin("tiles", url, sizeof(url)));
    store_end();
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_urls();
    test_fingerprint();
    test_saved();
    test_moved();
    TEST_MAIN_END();
}
