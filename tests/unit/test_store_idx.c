/* test_store_idx.c — an app store source's catalog (os/store_idx.c, docs/store.md): the
 * entries read, the user's language's name, kinds and broken entries left out, versions
 * compared, and the signature checked (a key and signature from tools/mked25519vec.py). */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/lang.h"
#include "os/store_idx.h"
#include "pda.h"
#include "test.h"
#include "test_data.h"

#include "ed25519_vectors.h"

#define SUM "\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\""

static const char INDEX[] =
    "{\"store\": 1, \"name\": \"Test Store\", \"updated\": \"2026-12-10T12:00:00Z\", \"next_key\": null,\n"
    " \"apps\": [\n"
    "  {\"id\": \"bible\", \"kind\": \"app\", \"name\": \"Bible\", \"names\": {\"de\": \"Bibel\", \"fr\": \"Bible FR\"},\n"
    "   \"version\": \"1.2\", \"api\": 1, \"revision\": 36, \"author\": \"BatteryJuice4\", \"summary\": \"Translations\",\n"
    "   \"categories\": [\"Reading\", \"Utilities\"], \"languages\": [\"en\", \"de\"], \"needs\": [\"net\", \"records\"],\n"
    "   \"uses\": {\"location\": \"needed\", \"camera\": \"optional\", \"telepathy\": \"needed\", \"nfc\": 3},\n"
    "   \"size\": 412345, \"sha256\": " SUM ", \"icon_sha256\": " SUM ", \"price\": 0, \"updated\": \"2026-12-10\",\n"
    "   \"later\": {\"keys\": [1, 2]}},\n"
    "  {\"id\": \"plug\", \"kind\": \"plugin\", \"for\": \"studio\", \"name\": \"P\", \"version\": \"1\", \"sha256\": " SUM "},\n"
    "  {\"id\": \"Bad Id\", \"name\": \"B\", \"version\": \"1\", \"sha256\": " SUM "},\n"
    "  {\"id\": \"nosum\", \"name\": \"N\", \"version\": \"1\", \"sha256\": \"12\"},\n"
    "  {\"id\": \"future\", \"name\": \"F\", \"version\": \"2\", \"api\": 1, \"revision\": 9999, \"sha256\": " SUM "},\n"
    "  {\"id\": \"tiles\", \"version\": \"1.0\", \"api\": 1, \"sha256\": " SUM "}\n"
    " ]}\n";

static void test_parse(void)
{
    static store_app_t apps[8];
    store_idx_t idx;
    CHECK(store_idx_parse(INDEX, strlen(INDEX), &idx, apps, 8));
    CHECK(!strcmp(idx.name, "Test Store"));
    CHECK(!idx.has_next_key);
    CHECK_EQ(idx.count, 3);
    CHECK_EQ(idx.skipped, 3); /* the plugin, the bad id, the bad sum */
    CHECK(!strcmp(apps[0].id, "bible") && !strcmp(apps[0].name, "Bible"));
    CHECK(!strcmp(apps[0].version, "1.2") && apps[0].api == 1 && apps[0].revision == 36 && !apps[0].too_new);
    CHECK(!strcmp(apps[0].category, "Reading") && !strcmp(apps[0].languages, "en de"));
    CHECK_EQ(apps[0].needs, STORE_NEEDS_NET | STORE_NEEDS_RECORDS);
    CHECK_EQ(apps[0].parts, HAL_FEAT(PDA_FEAT_LOCATION)); /* an unknown name is left out */
    CHECK_EQ(apps[0].parts_opt, HAL_FEAT(PDA_FEAT_CAMERA));
    CHECK_EQ(apps[0].size, 412345u);
    CHECK(apps[0].sha256[0] == 0x01 && apps[0].sha256[31] == 0xef);
    CHECK(apps[0].has_icon && !apps[0].has_page);
    CHECK(!strcmp(apps[1].id, "future") && apps[1].too_new);
    CHECK(!strcmp(apps[2].name, "tiles")); /* no name: the id */

    /* the user's language picks the name */
    const char *de[] = {"de-AT"};
    lang_user_set(de, 1);
    CHECK(store_idx_parse(INDEX, strlen(INDEX), &idx, apps, 8));
    CHECK(!strcmp(apps[0].name, "Bibel"));

    /* room for one: the rest counted as more */
    CHECK(store_idx_parse(INDEX, strlen(INDEX), &idx, apps, 1));
    CHECK(idx.count == 1 && idx.more);

    /* not an index */
    CHECK(!store_idx_parse("{\"apps\": []}", 12, &idx, apps, 8));
    CHECK(!store_idx_parse("{\"store\": 1, \"apps\": [", 21, &idx, apps, 8));
    CHECK(!store_idx_parse("[]", 2, &idx, apps, 8));
}

static void test_versions(void)
{
    CHECK(store_version_cmp("1.10", "1.9") > 0);
    CHECK(store_version_cmp("1.9", "1.10") < 0);
    CHECK(store_version_cmp("2.0", "2.0") == 0);
    CHECK(store_version_cmp("1.0.1", "1.0") > 0);
    CHECK(store_version_cmp("1.0", "1.0.1") < 0);
    CHECK(store_version_cmp("1.0", "1.0b") > 0);
    CHECK(store_version_cmp("1.0b", "1.0c") < 0);
    CHECK(store_version_cmp("10", "9") > 0);
}

static void test_signed(void)
{
    /* the vectors' third good one signs "Almanac store index" */
    for (unsigned i = 0; i < sizeof(ED_VEC) / sizeof(ED_VEC[0]); i++) {
        if (ED_VEC[i].good && ED_VEC[i].len == 19) {
            CHECK(store_idx_signed(ED_VEC[i].msg, 19, (const uint8_t *)ED_VEC[i].sig,
                                   (const uint8_t *)ED_VEC[i].pub));
            CHECK(!store_idx_signed("Almanac store indeX", 19, (const uint8_t *)ED_VEC[i].sig,
                                    (const uint8_t *)ED_VEC[i].pub));
            return;
        }
    }
    CHECK(false);
}

#define H64 "abababababababababababababababababababababababababababababababab"

static void test_page(void)
{
    static const char page[] =
        "{\"id\": \"tiles\", \"description\": \"Slide **them**.\", \"changes\": \"Faster.\","
        " \"versions\": ["
        "  {\"version\": \"1.1\", \"date\": \"2026-12-11\", \"size\": 900, \"sha256\": "
        "\"" H64 "\", \"api\": 1, \"changes\": \"Faster.\"},"
        "  {\"version\": \"../x\", \"sha256\": \"" H64 "\"},"
        "  {\"version\": \"1.0\", \"sha256\": \"nope\"},"
        "  {\"version\": \"0.9\", \"date\": \"2026-11-01\", \"size\": 800, \"sha256\": \"" H64
        "\", \"api\": 1, \"revision\": 9999, \"changes\": \"\"}],"
        " \"later\": {\"a\": [1, 2]}}";
    static store_page_t p;
    char text[256];
    CHECK(store_page_parse(page, strlen(page), &p, text, sizeof(text)));
    CHECK(!strcmp(text + p.description, "Slide **them**."));
    CHECK(!strcmp(text + p.changes, "Faster."));
    CHECK(p.nversions == 2);
    CHECK(!strcmp(p.versions[0].version, "1.1") && p.versions[0].size == 900);
    CHECK(!strcmp(text + p.versions[0].changes, "Faster.") && !p.versions[0].too_new);
    CHECK(!strcmp(p.versions[1].version, "0.9") && !strcmp(p.versions[1].date, "2026-11-01"));
    CHECK(p.versions[1].too_new && text[p.versions[1].changes] == '\0');
    CHECK(p.versions[1].sha256[0] == 0xab);
    /* an old page: no versions; the text arena running out leaves "" */
    CHECK(store_page_parse("{\"description\": \"D\"}", 20, &p, text, sizeof(text)));
    CHECK(p.nversions == 0 && !strcmp(text + p.description, "D") && text[p.changes] == '\0');
    CHECK(store_page_parse(page, strlen(page), &p, text, 4) && strlen(text + p.description) < 4);
    CHECK(!store_page_parse("{\"description\": ", 16, &p, text, sizeof(text)));
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    hal_fs_mkdir("/flash");
    test_parse();
    test_versions();
    test_signed();
    test_page();
    TEST_MAIN_END();
}
