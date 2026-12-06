/* test_net.c — the remembered Wi-Fi networks (os/net.c): the list's rules (newest first,
 * one per name, at most 8, the oldest dropped), the file /flash/wifi.json (names and
 * passwords with JSON escapes, a damaged file, duplicates), forgetting, and the move of
 * the settings' single network into the file. */
#include <stdio.h>
#include <string.h>

#include "os/cfg.h"
#include "os/fs.h"
#include "os/net.h"
#include "hal.h"
#include "test.h"
#include "test_data.h"

static net_saved_t g_list[NET_SAVED_MAX];

static void put(const char *text)
{
    CHECK_EQ(fs_write_file(NET_FILE, text, (int)strlen(text)), 0);
}

static void test_rules(void)
{
    net_saved_t l[NET_SAVED_MAX];
    memset(l, 0, sizeof(l));
    int n = 0;
    char name[16];
    for (int i = 1; i <= 10; i++) {
        snprintf(name, sizeof(name), "net%d", i);
        n = net_list_add(l, n, name, "pw");
    }
    CHECK_EQ(n, NET_SAVED_MAX); /* net3..net10, newest first */
    CHECK(!strcmp(l[0].ssid, "net10") && !strcmp(l[7].ssid, "net3"));
    n = net_list_add(l, n, "net5", "new"); /* joined again: first, once */
    CHECK_EQ(n, NET_SAVED_MAX);
    CHECK(!strcmp(l[0].ssid, "net5") && !strcmp(l[0].pass, "new"));
    int fives = 0;
    for (int i = 0; i < n; i++) {
        fives += !strcmp(l[i].ssid, "net5");
    }
    CHECK_EQ(fives, 1);
    CHECK(!strcmp(l[7].ssid, "net3")); /* nothing dropped: it was already there */
    n = net_list_remove(l, n, "net3");
    CHECK_EQ(n, 7);
    CHECK(!l[7].ssid[0] && !l[7].pass[0]); /* no password left behind */
    CHECK_EQ(net_list_remove(l, n, "absent"), 7);
}

static void test_file(void)
{
    hal_fs_remove(NET_FILE);
    CHECK_EQ(net_saved_list(g_list, NET_SAVED_MAX), 0);
    /* Names and passwords that need escaping. */
    put("{\"networks\":[{\"ssid\":\"Caf\\u00e9 \\\"Corner\\\"\",\"pass\":\"a\\\\b\"},"
                  "{\"ssid\":\"Home\",\"pass\":\"x\"},{\"ssid\":\"Home\",\"pass\":\"older\"},"
                  "{\"ssid\":\"\",\"pass\":\"none\"},{\"ssid\":\"Open\"}],\"future\":1}");
    int n = net_saved_list(g_list, NET_SAVED_MAX);
    CHECK_EQ(n, 3); /* the second Home and the nameless one are dropped */
    CHECK(!strcmp(g_list[0].ssid, "Caf\xc3\xa9 \"Corner\"") && !strcmp(g_list[0].pass, "a\\b"));
    CHECK(!strcmp(g_list[1].ssid, "Home") && !strcmp(g_list[1].pass, "x"));
    CHECK(!strcmp(g_list[2].ssid, "Open") && !g_list[2].pass[0]);
    char pw[HAL_WIFI_PASS_MAX + 1];
    CHECK(net_saved_password("Home", pw, sizeof(pw)) && !strcmp(pw, "x"));
    CHECK(!net_saved_password("Elsewhere", pw, sizeof(pw)));

    /* Forgetting rewrites the file; the escapes survive a write and a read. */
    net_forget("Home");
    n = net_saved_list(g_list, NET_SAVED_MAX);
    CHECK_EQ(n, 2);
    CHECK(!strcmp(g_list[0].ssid, "Caf\xc3\xa9 \"Corner\"") && !strcmp(g_list[0].pass, "a\\b"));
    char text[512];
    int len = fs_read_file(NET_FILE, text, sizeof(text) - 1);
    CHECK(len > 0);
    text[len > 0 ? len : 0] = '\0';
    CHECK(strstr(text, "\"Home\"") == NULL);

    /* A damaged file: what was read before the damage is kept. */
    put("{\"networks\":[{\"ssid\":\"A\",\"pass\":\"1\"},{\"ssid\":");
    n = net_saved_list(g_list, NET_SAVED_MAX);
    CHECK_EQ(n, 1);
    CHECK(!strcmp(g_list[0].ssid, "A"));
    put("not json");
    CHECK_EQ(net_saved_list(g_list, NET_SAVED_MAX), 0);
}

/* The longest password (63), which the old settings store could not hold. */
static void test_long(void)
{
    hal_fs_remove(NET_FILE);
    net_saved_t l[NET_SAVED_MAX];
    char longpw[HAL_WIFI_PASS_MAX + 1], longid[HAL_WIFI_SSID_MAX + 1];
    memset(longpw, 'p', HAL_WIFI_PASS_MAX);
    longpw[HAL_WIFI_PASS_MAX] = '\0';
    memset(longid, 'n', HAL_WIFI_SSID_MAX);
    longid[HAL_WIFI_SSID_MAX] = '\0';
    int n = net_list_add(l, 0, longid, longpw);
    CHECK_EQ(n, 1);
    char json[256];
    snprintf(json, sizeof(json), "{\"networks\":[{\"ssid\":\"%s\",\"pass\":\"%s\"}]}", longid,
             longpw);
    put(json);
    char pw[HAL_WIFI_PASS_MAX + 1];
    CHECK(net_saved_password(longid, pw, sizeof(pw)) && !strcmp(pw, longpw));
}

/* The single network the settings kept before 2026-12-06 moves into the file at start. */
static void test_migrate(void)
{
    hal_fs_remove(NET_FILE);
    cfg_clear();
    char longpw[HAL_WIFI_PASS_MAX + 1];
    memset(longpw, 'q', 39); /* the settings store held at most 39 characters */
    longpw[39] = '\0';
    CHECK(cfg_set_str("wifi.ssid", "OldNet"));
    CHECK(cfg_set_str("wifi.pass", longpw));
    net_init();
    CHECK(!cfg_get_str("wifi.ssid", "")[0] && !cfg_get_str("wifi.pass", "")[0]);
    int n = net_saved_list(g_list, NET_SAVED_MAX);
    CHECK_EQ(n, 1);
    CHECK(!strcmp(g_list[0].ssid, "OldNet") && !strcmp(g_list[0].pass, longpw));
    net_init(); /* nothing more to move */
    CHECK_EQ(net_saved_list(g_list, NET_SAVED_MAX), 1);
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_rules();
    test_file();
    test_long();
    test_migrate();
    TEST_MAIN_END();
}
