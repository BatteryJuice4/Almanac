/* test_part.c — built-in parts and modules (os/part.c, docs/porting.md): which one a
 * feature comes from, the user's choice, who hears what when a module comes and goes,
 * powering a built-in part only while it is used, and the names. */
#include <string.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/evt.h"
#include "os/part.h"
#include "test.h"
#include "test_data.h"

void fake_parts(const hal_part_t *parts, int n);
bool fake_part_powered(int i);

static const hal_part_t s_parts[] = {
    {"Own GPS", HAL_FEAT(PDA_FEAT_LOCATION), EXP_FLAG_UART | EXP_FLAG_APP_POWER, 9600, "gps"},
    {"Own radio", HAL_FEAT(PDA_FEAT_MESH), EXP_FLAG_UART, 115200, NULL},
};
static const exp_module_t s_gps = {.vendor = EXP_VENDOR_PICO_PDA, .product = EXP_PRODUCT_GPS};
static const exp_module_t s_cam = {.vendor = EXP_VENDOR_PICO_PDA, .product = EXP_PRODUCT_CAMERA};
static const exp_module_t s_other = {.vendor = 0x1234, .product = EXP_PRODUCT_GPS};

/* How often the feature's service heard `id` in the events waiting, and the last
 * EVT_FEATURE about it (-1: none). */
static int heard(int feat, int id, int *moved)
{
    evt_t e;
    int n = 0;
    *moved = -1;
    while (evt_poll(&e)) {
        if (part_event(&e, feat) == id) {
            n++;
        }
        if (e.type == EVT_FEATURE && e.ctl.id == feat) {
            *moved = e.ctl.value;
        }
    }
    return n;
}

static void exp_news(int id)
{
    evt_post_ctl(EVT_EXP, (unsigned)id, 0);
}

static void test_names(void)
{
    for (int f = 1; f < PDA_FEAT_COUNT; f++) {
        CHECK(part_name(f) && part_title(f));
        CHECK_EQ(part_by_name(part_name(f)), f);
        CHECK(strlen(part_name(f)) + 5 < CFG_KEY_MAX); /* "part.<name>" */
    }
    CHECK_EQ(part_by_name("location"), PDA_FEAT_LOCATION);
    CHECK_EQ(part_by_name("telepathy"), 0);
    CHECK(!part_name(0) && !part_name(PDA_FEAT_COUNT) && !part_name(-1));
    CHECK_EQ(part_src(0), PDA_HERE_NO);
    CHECK_EQ(part_src(9999), PDA_HERE_NO);
    CHECK_EQ(part_src(-5), PDA_HERE_NO);
}

static void test_module_only(void)
{
    int moved;
    fake_parts(NULL, 0);
    part_init();
    part_start();
    CHECK_EQ(part_src(PDA_FEAT_LOCATION), PDA_HERE_NO);
    CHECK_EQ(part_src(PDA_FEAT_NFC), PDA_HERE_BUILTIN);
    heard(0, 0, &moved);

    CHECK(!part_module_in(&s_gps)); /* nobody keeps it on */
    exp_news(EXP_EV_READY);
    CHECK_EQ(part_src(PDA_FEAT_LOCATION), PDA_HERE_MODULE);
    CHECK_EQ(heard(PDA_FEAT_LOCATION, EXP_EV_READY, &moved), 1);
    CHECK_EQ(moved, PDA_HERE_MODULE);
    exp_news(HAL_EXP_EV_UART); /* another feature's service is not bothered */
    CHECK_EQ(heard(PDA_FEAT_MESH, HAL_EXP_EV_UART, &moved), 0);

    part_module_out();
    exp_news(EXP_EV_REMOVED);
    CHECK_EQ(part_src(PDA_FEAT_LOCATION), PDA_HERE_NO);
    CHECK_EQ(heard(PDA_FEAT_LOCATION, EXP_EV_REMOVED, &moved), 1);
    CHECK_EQ(moved, PDA_HERE_NO);

    /* A service waiting for it has it kept on as soon as it is in. */
    part_keep_on(PDA_FEAT_LOCATION, true);
    CHECK(!part_module_in(&s_cam));
    part_module_out();
    CHECK(part_module_in(&s_gps));
    part_module_out();
    CHECK(!part_module_in(&s_gps)); /* the wish went with the module */
    part_module_out();
    CHECK(!part_module_in(&s_other)); /* another maker's module with the same number */
    CHECK_EQ(part_src(PDA_FEAT_LOCATION), PDA_HERE_NO);
    part_module_out();
    heard(0, 0, &moved);
}

static void test_built_in(void)
{
    int moved;
    fake_parts(s_parts, 2);
    part_init();
    CHECK_EQ(part_src(PDA_FEAT_LOCATION), PDA_HERE_BUILTIN);
    CHECK(!fake_part_powered(1)); /* not before the services are ready */
    part_start();
    CHECK(!fake_part_powered(0) && fake_part_powered(1)); /* the GPS waits for its app */
    CHECK_EQ(heard(PDA_FEAT_MESH, EXP_EV_READY, &moved), 1);
    CHECK(!strcmp(part_provider(PDA_FEAT_LOCATION), "Own GPS"));

    part_app_starting("gps");
    CHECK(fake_part_powered(0) && part_powered(PDA_FEAT_LOCATION));
    CHECK_EQ(heard(PDA_FEAT_LOCATION, EXP_EV_READY, &moved), 1);
    part_keep_on(PDA_FEAT_LOCATION, true); /* recording */
    part_app_stopped("gps");
    CHECK(fake_part_powered(0));
    part_keep_on(PDA_FEAT_LOCATION, false);
    CHECK(!fake_part_powered(0) && !part_powered(PDA_FEAT_LOCATION));

    /* A camera module changes nothing for the GPS. */
    part_module_in(&s_cam);
    exp_news(EXP_EV_READY);
    CHECK_EQ(heard(PDA_FEAT_LOCATION, EXP_EV_READY, &moved), 0);
    part_module_out();
    exp_news(EXP_EV_REMOVED);
    CHECK_EQ(heard(PDA_FEAT_LOCATION, EXP_EV_REMOVED, &moved), 0);
}

static void test_both(void)
{
    int moved;
    part_keep_on(PDA_FEAT_LOCATION, true); /* recording with the built-in one */
    CHECK(fake_part_powered(0));
    heard(0, 0, &moved);

    CHECK(part_module_in(&s_gps)); /* the module takes over, kept on */
    exp_news(EXP_EV_READY);
    CHECK_EQ(part_src(PDA_FEAT_LOCATION), PDA_HERE_MODULE);
    CHECK(part_has_both(PDA_FEAT_LOCATION) && !part_has_both(PDA_FEAT_MESH));
    CHECK(!fake_part_powered(0));
    CHECK_EQ(heard(PDA_FEAT_LOCATION, EXP_EV_READY, &moved), 1);
    CHECK_EQ(moved, PDA_HERE_MODULE);

    part_module_out(); /* and back: the service never hears that it went */
    exp_news(EXP_EV_REMOVED);
    CHECK_EQ(part_src(PDA_FEAT_LOCATION), PDA_HERE_BUILTIN);
    CHECK(fake_part_powered(0));
    evt_t e;
    int ready = 0, removed = 0;
    while (evt_poll(&e)) {
        int id = part_event(&e, PDA_FEAT_LOCATION);
        ready += id == EXP_EV_READY;
        removed += id == EXP_EV_REMOVED;
    }
    CHECK_EQ(ready, 1);
    CHECK_EQ(removed, 0);

    /* The user's choice: the built-in one, module or not; kept. */
    part_set_builtin(PDA_FEAT_LOCATION, true);
    CHECK(!part_module_in(&s_gps));
    exp_news(EXP_EV_READY);
    CHECK_EQ(part_src(PDA_FEAT_LOCATION), PDA_HERE_BUILTIN);
    CHECK(fake_part_powered(0));
    CHECK_EQ(heard(PDA_FEAT_LOCATION, EXP_EV_READY, &moved), 0);
    part_set_builtin(PDA_FEAT_LOCATION, false); /* changed while it is in */
    CHECK_EQ(part_src(PDA_FEAT_LOCATION), PDA_HERE_MODULE);
    CHECK(!fake_part_powered(0));
    CHECK_EQ(heard(PDA_FEAT_LOCATION, EXP_EV_READY, &moved), 1);
    part_set_builtin(PDA_FEAT_LOCATION, true);
    CHECK_EQ(part_src(PDA_FEAT_LOCATION), PDA_HERE_BUILTIN);
    CHECK(fake_part_powered(0));
    part_module_out();

    part_init(); /* a restart */
    CHECK(part_prefers_builtin(PDA_FEAT_LOCATION));
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_names();
    test_module_only();
    test_built_in();
    test_both();
    TEST_MAIN_END();
}
