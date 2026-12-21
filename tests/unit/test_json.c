/* test_json.c — JSON pull reader and string writer. */
#include <string.h>

#include "os/json.h"
#include "test.h"
#include "test_data.h"

static json_t J(const char *s)
{
    json_t j;
    json_init(&j, s, strlen(s));
    return j;
}

static int32_t dec(const char *text, int decimals, bool *ok)
{
    json_t j;
    json_init(&j, text, strlen(text));
    int32_t v = -12345;
    *ok = json_get_dec(&j, decimals, &v);
    return v;
}

static void test_dec(void)
{
    bool ok;
    CHECK_EQ(dec("5.9", 1, &ok), 59);
    CHECK(ok);
    CHECK_EQ(dec("5.96", 1, &ok), 60);
    CHECK_EQ(dec("-0.25", 1, &ok), -3);
    CHECK_EQ(dec("-0.24", 1, &ok), -2);
    CHECK_EQ(dec("12", 2, &ok), 1200);
    CHECK_EQ(dec("0", 1, &ok), 0);
    CHECK_EQ(dec("1016.8", 0, &ok), 1017);
    CHECK_EQ(dec("2.5e3", 0, &ok), 2500);
    CHECK_EQ(dec("12.5E-1", 1, &ok), 13);
    CHECK_EQ(dec("40.712775", 4, &ok), 407128);
    CHECK_EQ(dec("-74.0059728", 4, &ok), -740060);
    CHECK_EQ(dec("0.000001", 1, &ok), 0);
    CHECK(ok);
    CHECK_EQ(dec("3.14159265358979323846264338327950288", 3, &ok), 3142);
    CHECK(ok);
    dec("\"5\"", 1, &ok);
    CHECK(!ok);
    dec("99999999999", 0, &ok);
    CHECK(!ok); /* too big */
    dec("1e", 0, &ok);
    CHECK(!ok);
}

/* A broken string leaves the output empty, never unterminated (found by tools/fuzz.sh). */
static void test_broken_strings(void)
{
    static const char *const bad[] = {"\"abc", "\"ab\\q\"", "\"ab\\u12x4\"", "\"a\tb\"", "12", "\"ab\\"};
    for (unsigned k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) {
        char out[8];
        memset(out, 'x', sizeof(out));
        json_t j;
        json_init(&j, bad[k], strlen(bad[k]));
        CHECK(!json_get_str(&j, out, sizeof(out)));
        CHECK_EQ(out[0], 0);
    }
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_dec();
    test_broken_strings();

    /* Object with every value type, nested containers skipped. */
    json_t j = J(" { \"a\": 12, \"b\" : true, \"s\": \"hi\\n\\\"x\\\" \\u00e9\", "
                 "\"skip\": {\"x\": [1, 2.5e3, {\"y\": null}], \"z\": \"]\"}, \"n\": -7 } ");
    char key[16], str[32];
    int32_t v = 0;
    bool b = false;
    int keys = 0;
    CHECK(json_obj_begin(&j));
    while (json_obj_key(&j, key, sizeof(key))) {
        keys++;
        if (!strcmp(key, "a")) {
            CHECK(json_get_int(&j, &v));
            CHECK_EQ(v, 12);
        } else if (!strcmp(key, "b")) {
            CHECK(json_get_bool(&j, &b));
            CHECK(b);
        } else if (!strcmp(key, "s")) {
            CHECK(json_get_str(&j, str, sizeof(str)));
            CHECK(!strcmp(str, "hi\n\"x\" \xc3\xa9"));
        } else if (!strcmp(key, "n")) {
            CHECK(json_get_int(&j, &v));
            CHECK_EQ(v, -7);
        } else {
            json_skip(&j);
        }
    }
    CHECK(!j.err);
    CHECK_EQ(keys, 5);
    CHECK(json_at_end(&j));

    /* Arrays, including empty ones and arrays of objects. */
    j = J("[]");
    CHECK(json_arr_begin(&j));
    CHECK(!json_arr_next(&j));
    CHECK(!j.err);

    j = J("[{\"t\":1},{\"t\":2},{}]");
    int sum = 0, n = 0;
    CHECK(json_arr_begin(&j));
    while (json_arr_next(&j)) {
        n++;
        CHECK(json_obj_begin(&j));
        while (json_obj_key(&j, key, sizeof(key))) {
            CHECK(json_get_int(&j, &v));
            sum += v;
        }
    }
    CHECK(!j.err);
    CHECK_EQ(n, 3);
    CHECK_EQ(sum, 3);

    /* Strings are cut to the buffer, not an error. */
    j = J("\"abcdefgh\"");
    char small[4];
    CHECK(json_get_str(&j, small, sizeof(small)));
    CHECK(!strcmp(small, "abc"));
    CHECK(!j.err);

    /* Malformed input sets err and never loops forever. */
    const char *bad[] = {"{\"a\" 1}", "{\"a\":1,}", "[1 2]", "{\"a\":", "\"open", "[tru]",
                         "{\"a\":1.5}", "{1:2}"};
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        j = J(bad[i]);
        if (json_peek(&j) == JSON_ARR) {
            json_arr_begin(&j);
            while (json_arr_next(&j)) {
                json_skip(&j);
            }
        } else if (json_peek(&j) == JSON_OBJ) {
            json_obj_begin(&j);
            while (json_obj_key(&j, key, sizeof(key))) {
                json_get_int(&j, &v);
            }
        } else {
            json_get_str(&j, str, sizeof(str));
        }
        if (!j.err) {
            fprintf(stderr, "accepted bad input %s\n", bad[i]);
        }
        CHECK(j.err);
    }

    /* Writer escapes and round-trips through the reader. */
    fs_writer_t w;
    CHECK_EQ(fs_writer_open(&w, "/flash/j.json"), 0);
    json_write_str(&w, "tab\tquote\" back\\ nl\n \x01");
    CHECK_EQ(fs_writer_commit(&w), 0);
    char buf[128];
    int len = fs_read_file("/flash/j.json", buf, sizeof(buf));
    CHECK(len > 0);
    CHECK(!strcmp(buf, "\"tab\\tquote\\\" back\\\\ nl\\n \\u0001\""));
    j = J(buf);
    CHECK(json_get_str(&j, str, sizeof(str)));
    CHECK(!strcmp(str, "tab\tquote\" back\\ nl\n \x01"));

    TEST_MAIN_END();
}
