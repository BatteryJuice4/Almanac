/*
 * test_port.c — the parts (firmware/drivers/) and the code every chip shares
 * (firmware/port/common/) on a PC port with simulated chips (port_fake.h).
 *   test_port        each part, through hal.h and the event queue
 *   test_port boot   the whole firmware from boot_start(), driven by its console and pen
 */
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include "boot.h"
#include "bringup.h"
#include "drivers/card.h"
#include "drivers/drv.h"
#include "drivers/fat_vol.h"
#include "hal.h"
#include "os/evt.h"
#include "os/os.h"
#include "os/portcheck.h"
#include "pins.h"
#include "port.h"
#include "port_fake.h"
#include "rv3032.h"
#include "tca8418.h"
#include "unit/test.h"

extern const drv_t drv_touch_tsc2007, drv_clock_rv3032, drv_keys_tca8418, drv_nfc_st25r3916,
    drv_power_bq25185;

/* The next event of a kind within two seconds; others are dropped. */
static bool next(evt_type_t type, evt_t *e)
{
    uint64_t end = hal_time_ms() + 2000;
    while (hal_time_ms() < end) {
        evt_get(e, 20);
        if (e->type == type) {
            return true;
        }
    }
    fprintf(stderr, "no event %d came\n", (int)type);
    return false;
}

static bool wait_for(bool (*fn)(void))
{
    for (int i = 0; i < 1000; i++) {
        if (fn()) {
            return true;
        }
        port_sleep_ms(10);
    }
    return false;
}

static void test_start(void)
{
    CHECK_EQ(drv_start_all(), 1); /* only the NFC chip isn't on the board */
    CHECK(drv_present(&drv_touch_tsc2007));
    CHECK(drv_present(&drv_clock_rv3032));
    CHECK(drv_present(&drv_keys_tca8418));
    CHECK(!drv_present(&drv_nfc_st25r3916));
    uint32_t f = hal_features();
    CHECK(f & HAL_FEAT(PDA_FEAT_TOUCH));
    CHECK(f & HAL_FEAT(PDA_FEAT_MODULES));
    CHECK(!(f & HAL_FEAT(PDA_FEAT_NFC)));
    CHECK(!(f & HAL_FEAT(PDA_FEAT_WIFI)));
}

static void test_display(void)
{
    CHECK_EQ(hal_lcd_info()->width, 240); /* turned to portrait */
    CHECK_EQ(hal_lcd_info()->height, 320);
    CHECK(hal_lcd_init());
    CHECK(fake_pin_is(PIN_LCD_BOOST_EN) && fake_pin_is(PIN_LCD_DISP));
    CHECK(!fake_pin_is(PIN_LCD_SCS));
    CHECK((fake_rtc_reg(RV3032_REG_PMU) & 0x40) == 0); /* CLKOUT on: the COM inversion */
    static uint8_t fb[240 * 320 / 2];
    CHECK(hal_lcd_info()->turned);
    memset(fb, 0x11, sizeof(fb));
    g_fake_sout_n = 0;
    g_fake_sout_us = 20000; /* a piece of 2048 bytes: the whole picture takes 100 ms */
    uint64_t t0 = port_time_us();
    hal_lcd_flush(fb, 0, 319);
    CHECK(port_time_us() - t0 < 60000); /* it goes out while the OS goes on... */
    memset(fb, 0x77, sizeof(fb));       /* ...and draws the next picture */
    fb[10 * 120 + 2] = 0x07;            /* pixel (5, 10) black, (4, 10) white */
    hal_lcd_flush(fb, 0, 319);          /* waits for the first */
    CHECK(port_time_us() - t0 >= 99000);
    /* turning off waits for the second, and clears: two frames of everything, one clear */
    hal_power_doze(true);
    CHECK_EQ(g_fake_sout_n, 2 * (1 + 240 * 42 + 1) + 2);
    const uint8_t *f = g_fake_sout;
    CHECK(f[0] == 0x01 && f[1] == 1 && f[2] == 0x00 && f[41] == 0x00);
    f += 1 + 240 * 42 + 1;
    CHECK(f[0] == 0x01 && f[1] == 1 && f[2] == 0xFF);
    CHECK_EQ(f[1 + 234 * 42], 235);            /* screen x = 5 is the panel's line 235 */
    CHECK_EQ(f[1 + 234 * 42 + 1 + 1], 0xFB);   /* y = 10: the 11th pixel */
    CHECK_EQ(f[1 + 235 * 42 + 1 + 1], 0xFF);
    CHECK_EQ(g_fake_sout[g_fake_sout_n - 2], 0x04);
    g_fake_sout_us = 0;
    CHECK(!fake_pin_is(PIN_LCD_BOOST_EN) && !fake_pin_is(PIN_LCD_DISP));
    CHECK(fake_rtc_reg(RV3032_REG_PMU) & 0x40); /* nothing feeds a panel that is off */
    hal_power_doze(false);
    CHECK(fake_pin_is(PIN_LCD_BOOST_EN) && fake_pin_is(PIN_LCD_DISP));
}

static void test_touch(void)
{
    evt_t e;
    hal_touch_raw(true);
    for (int round = 0; round < 3; round++) { /* the interrupt is armed again each time */
        fake_pen(true, 1000, 2000);
        CHECK(next(EVT_PEN_DOWN, &e));
        CHECK(e.pen.x == 1000 && e.pen.y == 2000);
        fake_pen(true, 1500, 2000);
        CHECK(next(EVT_PEN_MOVE, &e));
        CHECK_EQ(e.pen.x, 1500);
        fake_pen(false, 0, 0);
        CHECK(next(EVT_PEN_UP, &e));
        CHECK_EQ(e.pen.x, 1500);
    }
    hal_touch_raw(false);
}

static void test_clock(void)
{
    int64_t t = hal_rtc_get();
    CHECK(t >= 1795686060 - 60 && t <= 1795686060 + 5); /* 2026-11-26 09:41 UTC */
    hal_rtc_set(1795737600);                            /* 2026-11-27 00:00 */
    CHECK_EQ(fake_rtc_reg(RV3032_REG_DATE), 0x27);
    CHECK_EQ(fake_rtc_reg(RV3032_REG_HOURS), 0x00);
    CHECK(hal_rtc_get() - 1795737600 <= 1);
    hal_rtc_set_alarm(1795737600 + 7 * 3600 + 30 * 60);
    CHECK_EQ(fake_rtc_reg(RV3032_REG_ALM_HOUR) & 0x3F, 0x07);
    CHECK_EQ(fake_rtc_reg(RV3032_REG_ALM_MIN) & 0x7F, 0x30);
}

static void test_buttons(void)
{
    evt_t e;
    fake_pin_drive(50, FAKE_LOW); /* KEYS_GPIO: up */
    CHECK(next(EVT_KEY_DOWN, &e));
    CHECK_EQ(e.key.code, KEY_UP);
    fake_pin_drive(51, FAKE_LOW);
    CHECK(next(EVT_KEY_DOWN, &e));
    CHECK_EQ(e.key.code, KEY_DOWN);
    fake_pin_drive(50, FAKE_OPEN);
    CHECK(next(EVT_KEY_UP, &e));
    CHECK_EQ(e.key.code, KEY_UP);
    fake_pin_drive(51, FAKE_OPEN);
    CHECK(next(EVT_KEY_UP, &e));

    /* The matrix on the TCA8418: every button of the map, twice. */
    static const struct {
        int r, c;
        evt_key_t k;
    } map[] = {
#define ONE(r, c, k) {r, c, k},
        KEYPAD_MAP(ONE)
#undef ONE
    };
    for (unsigned i = 0; i < 2 * sizeof(map) / sizeof(map[0]); i++) {
        unsigned m = i % (sizeof(map) / sizeof(map[0]));
        uint8_t key = tca8418_key(map[m].r, map[m].c);
        fake_key((uint8_t)(key | 0x80));
        fake_key(key);
        CHECK(next(EVT_KEY_DOWN, &e));
        CHECK_EQ(e.key.code, map[m].k);
        CHECK(next(EVT_KEY_UP, &e));
        CHECK_EQ(e.key.code, map[m].k);
    }
}

static int g_bad_battery;

static bool battery_read(void)
{
    drv_state_t st;
    const char *note;
    for (int i = 0; drv_info(i, &st, &note); i++) {
        g_bad_battery += strstr(note, "no plausible reading") != NULL;
    }
    int mv = hal_battery_mv();
    return mv > 3900 && mv < 4100;
}

static bool on_usb(void)
{
    return hal_power_source() & HAL_PWR_USB;
}

static bool wheel_third(void)
{
    return hal_wheel_level() >= 20 && hal_wheel_level() <= 40;
}

static bool wheel_full(void)
{
    return hal_wheel_level() == 100;
}

static void test_power(void)
{
    evt_t e;
    fake_tca_input(TCA_VBUS_DET, true);
    fake_tca_input(TCA_CHG_STAT1, true);
    fake_key((uint8_t)(97 + TCA_VBUS_DET) | 0x80); /* GPI events: 97 + the pin */
    CHECK(next(EVT_POWER, &e));
    CHECK(wait_for(on_usb));
    CHECK(!(hal_power_source() & HAL_PWR_FAULT));
    CHECK(wait_for(battery_read));
    CHECK_EQ(g_bad_battery, 0); /* not once read with its divider off */
    CHECK(wait_for(wheel_third));
    fake_adc(PIN_WHEEL_ADC, 3300);
    CHECK(wait_for(wheel_full));
    hal_light_set(50);
    CHECK_EQ(g_fake_pwm_duty, 65535 / 4);
    hal_light_set(0);
    CHECK_EQ(g_fake_pwm_duty, 0);
    CHECK(hal_torch_present()); /* the flashlight (torch_pwm) */
    hal_torch_set(50);
    CHECK_EQ(g_fake_pwm_duty, 65535 / 4);
    hal_torch_set(0);
    CHECK_EQ(g_fake_pwm_duty, 0);
    hal_torch_flash(true);
    CHECK(fake_pin_is(PIN_TORCH_FLASH));
    hal_torch_flash(false);
    CHECK(!fake_pin_is(PIN_TORCH_FLASH));
}

#ifdef TCA_VIBRATE
static bool motor_on(void)
{
    return fake_tca_output(TCA_VIBRATE);
}
#else
static bool motor_on(void)
{
    return fake_pin_is(PIN_VIBRATE);
}
#endif

static bool motor_off(void)
{
    return !motor_on();
}

static bool sounding(void)
{
    return g_fake_pwm_duty == 32768;
}

static bool silent(void)
{
    return g_fake_pwm_duty == 0;
}

static void test_tones(void)
{
    CHECK(hal_features() & HAL_FEAT(PDA_FEAT_SOUND));
    CHECK(hal_features() & HAL_FEAT(PDA_FEAT_VIBRATE));
    CHECK(motor_off());
    static const hal_tone_t ring[] = {{3000, 40, true}, {0, 40, false}};
    hal_tones(ring, 2, 1000);
    for (int i = 0; i < 3; i++) { /* on and off again, by itself */
        CHECK(wait_for(sounding) && wait_for(motor_on));
        CHECK(wait_for(silent) && wait_for(motor_off));
    }
    static const hal_tone_t lasting[] = {{500, 30000, true}};
    hal_tones(lasting, 1, 1); /* in its place, at once */
    CHECK(wait_for(sounding) && wait_for(motor_on));
    hal_tones(NULL, 0, 0);
    CHECK(wait_for(silent) && wait_for(motor_off));
    static const hal_tone_t once[] = {{500, 20, true}};
    hal_tones(once, 1, 1);
    CHECK(wait_for(motor_on) && wait_for(motor_off) && wait_for(silent)); /* ends by itself */
}

static void test_modules(void)
{
    evt_t e;
    /* a module can't use the addresses of the parts this device has (there or not) */
    CHECK(hal_exp_i2c_own(0x34) && hal_exp_i2c_own(0x48) && hal_exp_i2c_own(0x51));
    CHECK(!hal_exp_i2c_own(0x49) && !hal_exp_i2c_own(0x50));
    CHECK(!hal_exp_present());
    fake_tca_input(TCA_EXP_DET, false); /* on the TCA8418 (Rev 0): a GPI event, then the level */
    fake_key((uint8_t)(97 + TCA_EXP_DET) | 0x80);
    CHECK(next(EVT_EXP, &e));
    CHECK(e.ctl.id == HAL_EXP_EV_DETECT && e.ctl.value == 1);
    CHECK(hal_exp_present());
    CHECK(!hal_exp_uart_open(9600)); /* not without power */
    hal_exp_power(true);
    CHECK(fake_tca_output(TCA_EXP_PWR_EN));
    CHECK(fake_pin_is(PIN_EXP_CS));
    CHECK(hal_exp_uart_open(9600));
    fake_uart_rx(PIN_EXP_UART_INST, "hello");
    CHECK(next(EVT_EXP, &e));
    CHECK_EQ(e.ctl.id, HAL_EXP_EV_UART);
    char b[16] = "";
    CHECK_EQ(hal_exp_uart_read((uint8_t *)b, sizeof(b)), 5);
    CHECK(!strcmp(b, "hello"));
    CHECK_EQ(hal_exp_uart_write((const uint8_t *)"ok", 2), 2);
    CHECK(fake_uart_tx(PIN_EXP_UART_INST, b, sizeof(b)) == 2 && !memcmp(b, "ok", 2));
    hal_exp_power(false);
    CHECK(!fake_tca_output(TCA_EXP_PWR_EN));
    CHECK(!fake_pin_is_output(PIN_EXP_CS)); /* nothing feeds it */
    CHECK_EQ(hal_exp_uart_write((const uint8_t *)"no", 2), 0);
}

static void test_parts(void)
{
    evt_t e;
    uint8_t b[16];
    CHECK_EQ(hal_part_count(), 1);
    CHECK(!strcmp(hal_part(0)->name, "GPS"));
    CHECK(!hal_part_uart_open(0, 9600)); /* off */
    hal_part_power(0, true);
    CHECK(fake_pin_is(52));
    CHECK(hal_part_uart_open(0, 9600));
    fake_uart_rx(1, "$GP");
    CHECK(next(EVT_PART, &e));
    CHECK(e.ctl.id == HAL_EXP_EV_UART && e.ctl.value == 0);
    CHECK_EQ(hal_part_uart_read(0, b, sizeof(b)), 3);
    fake_pin_drive(53, FAKE_LOW);
    CHECK(next(EVT_PART, &e));
    CHECK_EQ(e.ctl.id, HAL_EXP_EV_INT);
    fake_pin_drive(53, FAKE_OPEN);
    hal_part_power(0, false);
    CHECK(!fake_pin_is(52));
    CHECK(!hal_part_uart_open(0, 9600));
}

static bool card_off(void)
{
    return !fake_pin_is(PIN_SD_PWR);
}

static void check_line(void *ctx, const portcheck_line_t *l)
{
    (void)ctx;
    printf("  %-6s %-12s %s\n", portcheck_verdict(l->verdict), l->what, l->detail);
}

/* The card as a computer sees it over USB: formatted through that. */
static bool usb_read(void *ctx, uint32_t lba, uint8_t *buf, uint32_t n)
{
    (void)ctx;
    return card_io(false, lba, buf, n);
}

static bool usb_write(void *ctx, uint32_t lba, const uint8_t *buf, uint32_t n)
{
    (void)ctx;
    return card_io(true, lba, (void *)buf, n);
}

static bool usb_sync(void *ctx)
{
    (void)ctx;
    return card_sync();
}

static void test_files(void)
{
    hal_fs_init();
    CHECK(hal_fs_mounted("/flash"));
    CHECK_EQ(card_share(true), 0); /* a blank card */
    CHECK_EQ(card_sectors(), 131072);
    fat_blk_t usb = {NULL, usb_read, usb_write, usb_sync, card_sectors()};
    CHECK_EQ(fat_vol_format(FAT_VOL_SD, &usb, false, 0, NULL), 0);
    CHECK_EQ(card_share(false), 0);
    CHECK(hal_fs_mounted("/sd"));
    portcheck_sum_t sum;
    portcheck_run(check_line, NULL, &sum);
    CHECK_EQ(sum.failed, 0);
    CHECK_EQ(sum.absent, 0);
    CHECK(!card_off());
    CHECK(wait_for(card_off)); /* SD_IDLE_MS after the last file */
    hal_fs_entry_t e;
    CHECK(hal_fs_mkdir("/sd/PDA") >= 0); /* and back on by itself */
    CHECK(hal_fs_stat("/sd/PDA", &e) >= 0 && e.is_dir);
}

static void test_off(void)
{
    char keep[8] = "memo";
    fake_tca_input(TCA_EXP_DET, true); /* no module */
    CHECK(hal_power_can_off());
    CHECK(!hal_power_off(-1, keep, sizeof(keep))); /* the PC's port says no at the end */
    CHECK_EQ(g_fake_off_calls, 1);
    CHECK_EQ(g_fake_off_lines, 4); /* pen, the TCA8418, and the two buttons on pins */
    CHECK_EQ(g_fake_off_pins[0], PIN_TOUCH_PENIRQ);
    CHECK(fake_pin_is(PIN_LCD_BOOST_EN)); /* undone: the display is on again */
    CHECK_EQ(hal_power_resume(keep, sizeof(keep)), 0);
    /* With the pen on the screen it would wake at once: not asked. */
    fake_pin_drive(PIN_TOUCH_PENIRQ, FAKE_LOW);
    CHECK(!hal_power_off(-1, keep, sizeof(keep)));
    CHECK_EQ(g_fake_off_calls, 1);
    fake_pin_drive(PIN_TOUCH_PENIRQ, FAKE_HIGH);
}

/* ---- The whole firmware --------------------------------------------------------------------- */

static const char *s_app;

static bool in_app(void)
{
    const os_app_t *a = os_current_app();
    return a && !strcmp(a->name, s_app);
}

static int boot(void)
{
    fake_card_format();
    boot_start();
    s_app = "digitizer"; /* no calibration yet: the first start asks for it */
    CHECK(wait_for(in_app));
    fake_type("status\ncheck\napp memo\n");
    s_app = "memo";
    CHECK(wait_for(in_app));
    fake_type("app calc\n");
    s_app = "calc";
    CHECK(wait_for(in_app));
    fflush(stdout);
    if (g_test_failures) {
        return 1;
    }
    printf("ok\n");
    fflush(stdout);
    _Exit(0); /* the firmware's tasks never end */
}

/* `test_port bringup`: the console's bringup on the simulated board, for tools/bringup.py's
 * test (ctest tools.bringup); the lines' own checks are in test_bringup. */
static int bringup_only(void)
{
    evt_init();
    hal_common_init();
    drv_start_all();
    hal_fs_init();
    bringup_run(BRINGUP_ALL, 0, true);
    fflush(stdout);
    _Exit(0);
}

static void test_bringup(void)
{
    /* through a pipe of its own: the lines go to stdout */
    fflush(stdout);
    FILE *f = tmpfile();
    CHECK(f != NULL);
    if (!f) {
        return;
    }
    int keep = dup(1);
    dup2(fileno(f), 1);
    bringup_run(BRINGUP_ALL, 0, true);
    fflush(stdout);
    dup2(keep, 1);
    close(keep);
    rewind(f);
    char line[256];
    int parts = 0, states = 0, ends = 0, done = 0, card = 0, sleep_absent = 0, speech = 0;
    while (fgets(line, sizeof(line), f)) {
        parts += !strncmp(line, "@part ", 6);
        states += !strncmp(line, "@state ", 7);
        ends += !strncmp(line, "@state-end ", 11);
        done += !strncmp(line, "@done ", 6);
        card += !strncmp(line, "@test card|ok|64 KB written", 27);
        sleep_absent += !strncmp(line, "@test sleep|-|", 14); /* the PC's port has no Pstate */
        speech += !strncmp(line, "@test speech|-|no voice", 23); /* no voice on its card */
        CHECK(line[0] == '@' || line[0] == '[');           /* nothing else: the tool reads it */
    }
    fclose(f);
    CHECK_EQ(parts, device_drv_count);
    CHECK_EQ(states, 5); /* awake, light-50, light-100, card-read, sleep */
    CHECK_EQ(ends, states);
    CHECK_EQ(card, 1);
    CHECK_EQ(sleep_absent, 1);
    CHECK_EQ(speech, 1);
    CHECK_EQ(done, 1);
    CHECK_EQ(g_fake_pwm_duty, 0u); /* the light is left off */
}

/* A card's text file, whole (for the card run's log). */
static int read_card(const char *path, char *buf, int cap)
{
    int fd = hal_fs_open(path, HAL_FS_READ);
    if (fd < 0) {
        return -1;
    }
    int n = hal_fs_read(fd, buf, cap - 1);
    hal_fs_close(fd);
    buf[n > 0 ? n : 0] = '\0';
    return n;
}

static bool card_has(const char *path)
{
    hal_fs_entry_t e;
    return hal_fs_stat(path, &e) == 0;
}

/* bringup_from_card: run.txt runs once, its lines in log.txt with their times; after a
 * sleep the next start adds how it went (the fake port pretends the wake). */
static void test_bringup_card(void)
{
    hal_fs_mkdir("/sd/PDA");
    hal_fs_mkdir("/sd/PDA/bringup");
    CHECK(!bringup_from_card()); /* nothing to run */
    int fd = hal_fs_open("/sd/PDA/bringup/run.txt", HAL_FS_WRITE);
    CHECK(fd >= 0);
    hal_fs_write(fd, "power 0 sleep wait=0\n", 21);
    hal_fs_close(fd);

    fflush(stdout);
    int keep = dup(1), null = open("/dev/null", O_WRONLY);
    dup2(null, 1); /* the console's copy of the lines: not wanted here */
    bool ran = bringup_from_card();
    fflush(stdout);
    dup2(keep, 1);
    close(keep);
    close(null);
    CHECK(ran);
    CHECK(!card_has("/sd/PDA/bringup/run.txt"));
    CHECK(card_has("/sd/PDA/bringup/run.done"));
    CHECK(!card_has("/sd/PDA/bringup/sleep.pending")); /* the PC's port cannot sleep: gone again */

    static char log[8192];
    CHECK(read_card("/sd/PDA/bringup/log.txt", log, sizeof(log)) > 0);
    int lines = 0, stamped = 0, states = 0;
    for (char *l = strtok(log, "\n"); l; l = strtok(NULL, "\n")) {
        lines++;
        char *sp = strchr(l, ' ');
        stamped += sp && l[0] >= '0' && l[0] <= '9';
        states += sp && !strncmp(sp + 1, "@state ", 7);
        if (lines == 1) {
            CHECK(sp && !strncmp(sp + 1, "@card 1|2|0|1|0", 15)); /* power, 0 s, sleep, no wait */
        }
    }
    CHECK_EQ(stamped, lines);
    CHECK_EQ(states, 5);

    /* a run that did sleep: the next start writes the note */
    fd = hal_fs_open("/sd/PDA/bringup/sleep.pending", HAL_FS_WRITE);
    hal_fs_close(fd);
    g_fake_wake_note = "last Pstate: 1003 ms (requested 1000 ms), retained SRAM check: PASS";
    CHECK(!bringup_from_card()); /* run.done does not run again */
    g_fake_wake_note = NULL;
    CHECK(!card_has("/sd/PDA/bringup/sleep.pending"));
    CHECK(read_card("/sd/PDA/bringup/log.txt", log, sizeof(log)) > 0);
    CHECK(strstr(log, "last Pstate: 1003 ms") != NULL);
    CHECK(strstr(log, "@woke") != NULL);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    fake_board_start();
    fake_adc(PIN_BATT_ADC, 2000); /* half of the battery's 4.0 V */
    fake_adc(PIN_WHEEL_ADC, 1000);
    if (argc > 1 && !strcmp(argv[1], "boot")) {
        return boot();
    }
    if (argc > 1 && !strcmp(argv[1], "bringup")) {
        fake_card_format();
        return bringup_only();
    }
    evt_init();
    hal_common_init();
    test_start();
    test_display();
    test_touch();
    test_clock();
    test_buttons();
    test_power();
    test_tones();
    test_modules();
    test_parts();
    test_files();
    test_off();
    test_bringup();
    test_bringup_card();
    fflush(stdout);
    if (g_test_failures) {
        fprintf(stderr, "%d failure(s)\n", g_test_failures);
    } else {
        printf("ok\n");
    }
    fflush(stdout);
    _Exit(g_test_failures != 0);
}
