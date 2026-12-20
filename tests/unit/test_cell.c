/* test_cell.c — the cellular service (os/cell.c) against the simulator's modem
 * (sim/cell_fake.c): starting up, a SIM PIN (wrong, then right), the network and the
 * signal, texts arriving (long ones in parts, joined; texts already on the SIM at
 * start; nothing saved twice; deleted from the SIM once saved), sending (in parts, a
 * refusal saved as failed), turning off (AT+CPOF first), a modem that stops answering,
 * unplugging. Texts are checked in the log, CELL_LOG. */
#include <stdio.h>
#include <string.h>

#include "cell_fake.h"
#include "hal.h"
#include "os/call.h"
#include "os/cell.h"
#include "os/cfg.h"
#include "os/evt.h"
#include "os/exp.h"
#include "os/fs.h"
#include "test.h"
#include "test_data.h"

extern uint64_t g_fake_time_ms;
void fake_exp_insert(const uint8_t *id, int (*i2c)(uint8_t, const uint8_t *, int, uint8_t *, int));
bool fake_exp_powered(void);
int fake_exp_uart_feed(const uint8_t *data, int len);
int fake_exp_uart_sent(uint8_t *buf, int cap);

int sim_link_feed(int feat, const uint8_t *data, int len)
{
    (void)feat;
    return fake_exp_uart_feed(data, len);
}

static int g_ints;
void sim_link_int(int feat)
{
    (void)feat;
    g_ints++;
}

static int g_ev[4], g_last_sent = -1, g_last_pin = -1;

static void pump(void)
{
    evt_t e;
    while (evt_poll(&e)) {
        if (e.type != EVT_EXP) {
            continue;
        }
        if (exp_handle(&e) || cell_handle(&e)) {
            continue;
        }
        if (e.ctl.id >= CELL_EV_STATUS && e.ctl.id <= CELL_EV_PIN) {
            g_ev[e.ctl.id - CELL_EV_STATUS]++;
            if (e.ctl.id == CELL_EV_SENT) {
                g_last_sent = e.ctl.value;
            } else if (e.ctl.id == CELL_EV_PIN) {
                g_last_pin = e.ctl.value;
            }
        }
    }
}

static void run(int ms)
{
    for (int i = 0; i < ms; i++) {
        g_fake_time_ms++;
        sim_cell_power(fake_exp_powered());
        sim_cell_tick();
        uint8_t b[256];
        int n;
        while ((n = fake_exp_uart_sent(b, sizeof(b))) > 0) {
            sim_cell_from_pda(b, n);
        }
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_UART, 0);
        pump();
        cell_tick();
        call_tick();
        pump();
    }
}

static bool script(const char *line)
{
    char buf[1024], *argv[96];
    snprintf(buf, sizeof(buf), "%s", line);
    int argc = 0;
    for (char *t = strtok(buf, " "); t && argc < 96; t = strtok(NULL, " ")) {
        argv[argc++] = t;
    }
    const char *why;
    bool ok = sim_cell_command(argc, argv, &why);
    if (!ok) {
        printf("  %s: %s\n", line, why);
    }
    return ok;
}

/* A file's lines that contain `has`. */
static int count_in(const char *path, const char *has)
{
    fs_reader_t r;
    if (fs_reader_open(&r, path) < 0) {
        return 0;
    }
    static char line[8192];
    int n, c = 0;
    while ((n = fs_reader_line(&r, line, sizeof(line))) >= 0) {
        c += strstr(line, has) != NULL;
    }
    fs_reader_close(&r);
    return c;
}

static int log_count(const char *has)
{
    return count_in(CELL_LOG, has);
}

static const exp_module_t MODEM = {.flags = EXP_FLAG_UART | EXP_FLAG_INT | EXP_FLAG_APP_POWER,
                                   .vendor = EXP_VENDOR_PICO_PDA,
                                   .product = EXP_PRODUCT_CELLULAR,
                                   .revision = 1,
                                   .max_ma = 20,
                                   .baud = 115200,
                                   .name = "Cellular Module"};

static void plug(void)
{
    uint8_t img[256];
    exp_build_id(&MODEM, img);
    sim_cell_plugged(true);
    fake_exp_insert(img, NULL);
    evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, 1);
    pump();
}

static void test_bars(void)
{
    CHECK_EQ(cell_bars_of_csq(99), -1);
    CHECK_EQ(cell_bars_of_csq(0), 0);
    CHECK_EQ(cell_bars_of_csq(9), 1);
    CHECK_EQ(cell_bars_of_csq(14), 2);
    CHECK_EQ(cell_bars_of_csq(19), 3);
    CHECK_EQ(cell_bars_of_csq(31), 4);
}

static void test_service(void)
{
    cfg_clear();
    cell_set_alerts(false); /* an alert waits for a tap: shown in tests/ui/messages.txt */
    hal_fs_remove(CELL_LOG);
    cell_init();
    plug();
    CHECK(cell_present());
    CHECK_EQ(cell_state(), CELL_OFF);
    CHECK(!fake_exp_powered()); /* off until turned on */

    /* A text waiting on the SIM before we start, and a PIN */
    CHECK(script("pin 4321"));
    CHECK(script("sms +447700900111 Waiting for you"));
    cell_set_on(true);
    run(400); /* before RDY: no answer yet */
    CHECK(fake_exp_powered());
    run(1500);
    CHECK_EQ(cell_state(), CELL_PIN);
    CHECK(!cell_enter_pin("12a4"));
    CHECK(cell_enter_pin("1111"));
    run(100);
    CHECK_EQ(g_last_pin, 0);
    CHECK_EQ(cell_state(), CELL_PIN);
    CHECK(cell_enter_pin("4321"));
    run(500);
    CHECK_EQ(g_last_pin, 1);
    CHECK_EQ(cell_state(), CELL_READY);
    CHECK(!strcmp(cell_operator(), "Almanac Mobile"));
    CHECK_EQ(cell_bars(), 4);
    CHECK(!cell_roaming());
    run(500);
    CHECK_EQ(log_count("Waiting for you"), 1);
    CHECK(script("stored 0")); /* deleted once saved */

    /* Arriving: a short one, a long one in 3 parts */
    int texts = g_ev[CELL_EV_TEXT - CELL_EV_STATUS];
    CHECK(script("sms +447700900222 Hello there"));
    run(300);
    CHECK_EQ(log_count("\"num\":\"+447700900222\""), 1);
    CHECK_EQ(log_count("\"unread\":true"), 2);
    char line[600] = "sms Bank ";
    for (int i = 0; i < 40; i++) {
        strcat(line, "word1234 "); /* 360 characters: 3 parts */
    }
    strcat(line, "end");
    CHECK(script(line));
    run(800);
    CHECK_EQ(log_count("word1234 word1234 end"), 1);
    CHECK_EQ(log_count("\"num\":\"Bank\""), 1);
    CHECK(script("stored 0"));
    CHECK_EQ(g_ev[CELL_EV_TEXT - CELL_EV_STATUS], texts + 2);
    CHECK(g_ints >= 2); /* RI pulled for each */

    /* Network changes */
    CHECK(script("network roaming"));
    run(200);
    CHECK(cell_roaming());
    CHECK(script("network searching"));
    run(200);
    CHECK_EQ(cell_state(), CELL_SEARCHING);
    CHECK(!cell_send("+447700900222", "no network"));
    CHECK(script("network home"));
    run(200);
    CHECK_EQ(cell_state(), CELL_READY);
    CHECK(script("signal 7"));
    cell_watch(true);
    run(200);
    CHECK_EQ(cell_bars(), 1);
    cell_watch(false);

    /* Sending: one part, then a long UCS-2 one in parts, then a refusal */
    CHECK(cell_send("+44 7700 900222", "Hi back"));
    CHECK(cell_sending());
    CHECK(!cell_send("+447700900222", "again")); /* one at a time */
    run(600);
    CHECK(!cell_sending());
    CHECK_EQ(g_last_sent, 1);
    CHECK(script("sent +447700900222 Hi back"));
    CHECK_EQ(log_count("\"out\":true,\"text\":\"Hi back\""), 1);
    char uni[400] = "";
    for (int i = 0; i < 20; i++) {
        strcat(uni, "\xCE\xB1\xCE\xB2\xCE\xB3 \xE2\x9C\x93 "); /* αβγ ✓ : 7 units */
    }
    uni[strlen(uni) - 1] = '\0';          /* no last space: the script's words would lose it */
    CHECK(cell_send("07700900333", uni)); /* 139 units: 3 parts of 67 */
    run(1500);
    CHECK_EQ(g_last_sent, 1);
    char want[480];
    snprintf(want, sizeof(want), "sent 07700900333 %s", uni);
    CHECK(script(want));
    CHECK(script("sentcount 2"));
    CHECK(script("fail 1"));
    CHECK(cell_send("+447700900222", "This one fails"));
    run(600);
    CHECK_EQ(g_last_sent, 0);
    CHECK_EQ(log_count("\"failed\":true,\"text\":\"This one fails\""), 1);
    CHECK(script("sentcount 2"));

    /* A text that arrives in parts while one is being sent: both fine */
    CHECK(cell_send("+447700900222", "Crossing"));
    CHECK(script("sms +447700900222 Crossed"));
    run(800);
    CHECK_EQ(log_count("Crossed"), 1);
    CHECK(script("sent +447700900222 Crossing"));

    /* Turning off: AT+CPOF, then the power */
    cell_set_on(false);
    run(200);
    CHECK_EQ(cell_state(), CELL_OFF);
    CHECK(!fake_exp_powered());
    CHECK(script("is off"));

    /* A text while off: the network keeps it; delivered when on again */
    CHECK(script("pin none"));
    CHECK(script("sms +447700900444 While you were out"));
    cell_set_on(true);
    run(2000);
    CHECK_EQ(cell_state(), CELL_READY);
    CHECK_EQ(log_count("While you were out"), 1);

    /* No SIM */
    cell_set_on(false);
    run(200);
    CHECK(script("sim none"));
    cell_set_on(true);
    run(1500);
    CHECK_EQ(cell_state(), CELL_NO_SIM);
    cell_set_on(false);
    run(200);
    CHECK(script("sim in"));

    /* A modem that stops answering while sending: the text fails, no hang */
    cell_set_on(true);
    run(1500);
    CHECK_EQ(cell_state(), CELL_READY);
    CHECK(script("silent on"));
    CHECK(cell_send("+447700900222", "Into the void"));
    run(6000);
    CHECK_EQ(g_last_sent, 0);
    CHECK(!cell_sending());
    CHECK(script("silent off"));

    /* Unplugged */
    fake_exp_insert(NULL, NULL);
    sim_cell_plugged(false);
    evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, 0);
    pump();
    CHECK(!cell_present());
    CHECK_EQ(cell_state(), CELL_NONE);
    CHECK(!cell_send("+447700900222", "gone"));
    CHECK(cell_on()); /* the setting stays */

    /* Saved once each */
    CHECK_EQ(log_count("Hello there"), 1);
}

/* Voice calls (os/call.c), on a phone. */
extern hal_keypad_t g_fake_keypad;
extern int64_t g_fake_rtc;
static void test_calls(void)
{
    static call_rec_t log[40];
    CHECK(!call_can()); /* a handheld with the module: no */
    CHECK(call_dial("07700900123") != NULL);
    g_fake_keypad = HAL_KEYPAD_PHONE;
    g_fake_rtc = 1797673260;
    hal_fs_remove(CALL_LOG);
    cfg_clear();
    cell_set_alerts(false);
    plug();
    cell_set_on(true);
    run(2000);
    CHECK_EQ(cell_state(), CELL_READY);
    CHECK(call_can());
    CHECK(call_dial("") != NULL);
    CHECK(call_dial("*100#") != NULL);

    /* made, answered, tones, mute, speaker, the other side ends it */
    CHECK(call_dial("+44 7700 900123") == NULL);
    CHECK_EQ(call_state(), CALL_DIALING);
    CHECK(call_dial("07700900124") != NULL); /* one at a time */
    run(600);
    CHECK_EQ(call_state(), CALL_ALERTING);
    CHECK(script("call alerting +447700900123"));
    CHECK(script("answer"));
    run(3200);
    CHECK_EQ(call_state(), CALL_ACTIVE);
    CHECK_EQ(call_secs(), 3);
    call_tone('5');
    call_tone('#');
    call_set_muted(true);
    call_set_speaker(true);
    run(200);
    CHECK(script("tones 5#"));
    CHECK(script("mute on"));
    CHECK(script("speaker on"));
    CHECK(script("hangup"));
    run(50);
    CHECK_EQ(call_state(), CALL_ENDED);
    run(CALL_ENDED_MS + 50);
    CHECK_EQ(call_state(), CALL_NONE);
    CHECK_EQ(call_log_read(log, 40), 1);
    CHECK_EQ(log[0].kind, CALL_K_OUT);
    CHECK_EQ(log[0].secs, 3);
    CHECK(!strcmp(log[0].num, "+447700900123"));

    /* busy; then rung off before the answer */
    CHECK(call_dial("07700900124") == NULL);
    run(600);
    CHECK(script("busy"));
    run(50);
    CHECK(!strcmp(call_status(), "Busy"));
    run(2000);
    CHECK(call_dial("07700900125") == NULL);
    run(600);
    call_hangup();
    run(2000);
    CHECK(script("call none"));

    /* taken; turned down; missed, with the number withheld */
    CHECK(script("ring +447700900200"));
    run(50);
    CHECK(call_ringing());
    call_answer();
    run(1100);
    CHECK_EQ(call_state(), CALL_ACTIVE);
    CHECK(!call_speaker()); /* each call starts at the ear */
    /* somebody else meanwhile gives up: missed */
    CHECK(script("ring 07700900201"));
    run(50);
    CHECK(call_waiting() && !strcmp(call_waiting(), "07700900201"));
    CHECK_EQ(call_state(), CALL_ACTIVE);
    CHECK(script("ringoff"));
    run(50);
    CHECK(!call_waiting());
    call_lid(true); /* closing the phone hangs up */
    run(2000);
    CHECK(script("call none"));
    CHECK(script("ring 07700900202"));
    run(50);
    call_lid(true); /* while ringing it only silences */
    run(50);
    CHECK(call_ringing());
    call_hangup();
    run(2000);
    CHECK(script("ring hidden"));
    run(50);
    CHECK(script("ringoff"));
    run(2000);
    int n = call_log_read(log, 40);
    CHECK_EQ(n, 7);
    static const int kind[] = {CALL_K_MISSED, CALL_K_DECLINED, CALL_K_IN, CALL_K_MISSED, CALL_K_OUT, CALL_K_OUT};
    int in = -1, miss = 0;
    for (int i = 0; i < n; i++) { /* (the missed one was logged before the call it came in ended) */
        in = log[i].kind == CALL_K_IN ? i : in;
        miss += log[i].kind == CALL_K_MISSED;
    }
    CHECK_EQ(miss, 2);
    CHECK(in >= 0 && log[in].secs == 1 && !strcmp(log[in].num, "+447700900200"));
    CHECK_EQ(log[0].kind, kind[0]);
    CHECK(!log[0].num[0]);
    CHECK_EQ(log[1].kind, kind[1]);
    call_log_remove(&log[1]);
    CHECK_EQ(call_log_read(log, 40), 6);

    /* one who waits rings here when the first call ends */
    CHECK(call_dial("07700900123") == NULL);
    run(600);
    CHECK(script("answer"));
    CHECK(script("ring 07700900203"));
    run(50);
    call_hangup();
    run(2000);
    CHECK(call_ringing());
    CHECK(!strcmp(call_number(), "07700900203"));
    CHECK(script("ringoff"));
    run(2000);
    CHECK(!call_busy());

    /* voicemail: counted, not saved as a text */
    int texts = log_count("\"num\"");
    CHECK(script("voicemail 3"));
    run(300);
    CHECK_EQ(call_vm_waiting(), 3);
    CHECK_EQ(log_count("\"num\""), texts);
    CHECK(script("stored 0"));
    CHECK(script("voicemail 0"));
    run(300);
    CHECK_EQ(call_vm_waiting(), 0);

    /* the modem stops answering during a call: it ends here too */
    CHECK(call_dial("07700900123") == NULL);
    run(600);
    CHECK(script("answer"));
    run(100);
    cell_set_on(false);
    run(2500);
    CHECK_EQ(call_state(), CALL_NONE);

    /* emergency: Cellular off and no SIM */
    CHECK(call_is_emergency("112"));
    CHECK(!call_is_emergency("1123"));
    CHECK(script("sim none"));
    CHECK(call_dial("07700900123") != NULL);
    CHECK(call_dial("112") == NULL);
    run(4000);
    CHECK(script("call alerting 112"));
    call_hangup();
    run(2000);
    CHECK(!call_busy());

    /* the list stays small: the older half goes */
    call_log_remove(NULL);
    CHECK_EQ(call_log_read(log, 40), 0);
    g_fake_keypad = HAL_KEYPAD_NONE;
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_bars();
    test_service();
    test_calls();
    TEST_MAIN_END();
}
