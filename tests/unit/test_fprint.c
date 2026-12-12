/* test_fprint.c — the fingerprint reader (docs/fingerprint.md): its packets
 * (os/fp_proto.c: building, checksums, other addresses, the start-up byte), and the PDA's
 * service (os/fprint.c) against the simulator's R503-type reader (sim/fprint_fake.c):
 * probing, enrolling (a smudge, two different fingers), scanning (one attempt per touch,
 * the tries kept in the settings), deleting, a reader that stops answering, unplugging. */
#include <stdio.h>
#include <string.h>

#include "fprint_fake.h"
#include "hal.h"
#include "os/cfg.h"
#include "os/evt.h"
#include "os/exp.h"
#include "os/fp_proto.h"
#include "os/fprint.h"
#include "test.h"
#include "test_data.h"

extern uint64_t g_fake_time_ms;
void fake_exp_insert(const uint8_t *id, int (*i2c)(uint8_t, const uint8_t *, int, uint8_t *, int));
bool fake_exp_powered(void);
int fake_exp_uart_feed(const uint8_t *data, int len);
int fake_exp_uart_sent(uint8_t *buf, int cap);

/* The fake reader's way to the PDA (sim.h) */
int sim_link_feed(int feat, const uint8_t *data, int len)
{
    (void)feat;
    return fake_exp_uart_feed(data, len);
}

/* ---- Packets ---- */

static int feed(fp_rx_t *r, const uint8_t *b, int n)
{
    int got = 0;
    for (int i = 0; i < n; i++) {
        got += fp_rx_byte(r, b[i]);
    }
    return got;
}

static void test_proto(void)
{
    /* The manual's GenImg command: EF 01 FF FF FF FF 01 00 03 01 00 05 */
    uint8_t f[FP_PACKET_MAX];
    uint8_t cmd = FP_GEN_IMG;
    int n = fp_build(FP_ADDR_DEFAULT, FP_PID_CMD, &cmd, 1, f);
    static const uint8_t GENIMG[] = {0xEF, 0x01, 0xFF, 0xFF, 0xFF, 0xFF,
                                     0x01, 0x00, 0x03, 0x01, 0x00, 0x05};
    CHECK_EQ(n, (int)sizeof(GENIMG));
    CHECK(!memcmp(f, GENIMG, sizeof(GENIMG)));

    fp_rx_t r;
    fp_rx_init(&r, FP_ADDR_DEFAULT);
    uint8_t c[5] = {FP_OK, 0x00, 0x07, 0x00, 0xB4};
    n = fp_build(FP_ADDR_DEFAULT, FP_PID_ACK, c, 5, f);
    uint8_t junk[3] = {0x00, 0xEF, 0x13};
    CHECK_EQ(feed(&r, junk, 3), 0);
    CHECK_EQ(feed(&r, f, n), 1);
    CHECK_EQ(r.p.pid, FP_PID_ACK);
    CHECK_EQ(r.p.len, 5);
    CHECK_EQ(fp_get16(r.p.content + 1), 7);
    f[n - 1] ^= 1; /* a damaged checksum */
    CHECK_EQ(feed(&r, f, n), 0);
    CHECK_EQ(r.bad, 1u);
    n = fp_build(0x12345678, FP_PID_ACK, c, 5, f); /* another address */
    CHECK_EQ(feed(&r, f, n), 0);
    uint8_t ready = FP_READY_BYTE;
    CHECK_EQ(feed(&r, &ready, 1), 1);
    CHECK_EQ(r.p.pid, 0);
    uint8_t big[FP_CONTENT_MAX + 1] = {0};
    CHECK_EQ(fp_build(FP_ADDR_DEFAULT, FP_PID_CMD, big, FP_CONTENT_MAX + 1, f), 0);
}

/* ---- The service ---- */

static int g_ev[8]; /* FPRINT_EV_* - FPRINT_EV_CHANGED, as the app sees them */
static int g_last_step, g_last_slot;

static void pump(void)
{
    evt_t e;
    while (evt_poll(&e)) {
        if (e.type != EVT_EXP) {
            continue;
        }
        if (exp_handle(&e) || fprint_handle(&e)) {
            continue;
        }
        if (e.ctl.id >= FPRINT_EV_CHANGED && e.ctl.id <= FPRINT_EV_ENROLL) {
            g_ev[e.ctl.id - FPRINT_EV_CHANGED]++;
            if (e.ctl.id == FPRINT_EV_ENROLL) {
                g_last_step = e.ctl.value;
            } else if (e.ctl.id == FPRINT_EV_MATCH) {
                g_last_slot = e.ctl.value;
            }
        }
    }
}

/* Runs ms of time: the reader's answers, the bytes both ways, the service's timeouts. */
static void run(int ms)
{
    for (int i = 0; i < ms; i++) {
        g_fake_time_ms++;
        sim_fprint_power(fake_exp_powered());
        sim_fprint_tick();
        uint8_t b[128];
        int n;
        while ((n = fake_exp_uart_sent(b, sizeof(b))) > 0) {
            sim_fprint_from_pda(b, n);
        }
        evt_post_ctl(EVT_EXP, HAL_EXP_EV_UART, 0); /* what the HAL would post */
        pump();
        fprint_tick();
        pump();
    }
}

static void script(const char *a, const char *b, const char *c, const char *d)
{
    char *argv[4] = {(char *)a, (char *)b, (char *)c, (char *)d};
    int argc = d ? 4 : c ? 3 : 2;
    const char *why;
    CHECK(sim_fprint_command(argc, argv, &why));
}

static const exp_module_t READER = {.flags = EXP_FLAG_UART | EXP_FLAG_APP_POWER,
                                    .vendor = EXP_VENDOR_PICO_PDA,
                                    .product = EXP_PRODUCT_FINGERPRINT,
                                    .revision = 1,
                                    .max_ma = 60,
                                    .baud = 57600,
                                    .app = "security",
                                    .name = "Fingerprint Reader"};

static void touch(const char *finger)
{
    script("finger", finger, NULL, NULL);
    run(600);
    script("finger", "none", NULL, NULL);
    run(400);
}

static void replug(const uint8_t *img)
{
    fake_exp_insert(NULL, NULL);
    sim_fprint_plugged(false);
    evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, 0);
    pump();
    run(10);
    sim_fprint_plugged(true);
    fake_exp_insert(img, NULL);
    evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, 1);
    pump();
}

static int matches(void)
{
    return g_ev[FPRINT_EV_MATCH - FPRINT_EV_CHANGED];
}

/* Somebody else's reader with their own finger (8) where ours (3) would be; then ours
 * again; then one swapped in behind the PDA's back, after the check at the start. */
static void test_other_reader(const uint8_t *img)
{
    char *same[1] = {"same"};
    const char *why;
    int before = matches();
    CHECK_EQ((int)strlen(cfg_get_str("fp.pair", "")), 32);

    replug(img);
    script("stored", "0", "8", NULL);
    script("stored", "1", "8", NULL);
    CHECK(fprint_usable()); /* not known yet */
    fprint_scan(true);
    run(300);
    CHECK(fprint_other() && !fprint_usable());
    touch("8");
    touch("3");
    CHECK_EQ(matches(), before);
    CHECK_EQ(cfg_get_int("fp.tries", 0), 0);
    CHECK_EQ(fprint_slots(), 1); /* ours are remembered, theirs not taken over */
    CHECK(!fprint_delete(0));
    fprint_scan(false);
    run(100);
    CHECK(fprint_enroll(1)); /* refused until the user lets the old ones go */
    run(400);
    CHECK_EQ(g_last_step, FPRINT_STEP_FAILED);
    script("slot", "0", "is", "8");

    replug(img);
    CHECK(sim_fprint_command(1, same, &why));
    script("stored", "5", "8", NULL); /* added on a PC: not one of ours */
    fprint_scan(true);
    run(300);
    CHECK(!fprint_other() && fprint_usable());
    CHECK_EQ(fprint_slots(), 1);
    touch("8");
    CHECK_EQ(matches(), before);
    touch("3");
    CHECK_EQ(matches(), before + 1);

    sim_fprint_plugged(false); /* swapped with the power on, unnoticed */
    sim_fprint_plugged(true);
    sim_fprint_power(true);
    script("stored", "0", "8", NULL);
    run(FPRINT_ANSWER_MS + 500); /* the lost answer is asked for again */
    CHECK(!fprint_other());      /* not noticed... */
    touch("8");
    CHECK_EQ(matches(), before + 1); /* ...until a match is checked */
    CHECK(fprint_other());
    fprint_scan(false);
    run(100);

    /* Moving to the new reader: what it held goes, the old one is no longer trusted. */
    char old[40];
    snprintf(old, sizeof(old), "%s", cfg_get_str("fp.pair", ""));
    fprint_forget();
    CHECK_EQ(fprint_slots(), 0);
    CHECK(fprint_enroll(0));
    run(500);
    script("slot", "0", "is", "empty");
    touch("3");
    touch("3");
    CHECK_EQ(g_last_step, FPRINT_STEP_DONE);
    CHECK_EQ(fprint_slots(), 1);
    CHECK(!fprint_other());
    CHECK(strcmp(old, cfg_get_str("fp.pair", "")) && strlen(cfg_get_str("fp.pair", "")) == 32);
    fprint_password_ok();
}

static void test_service(void)
{
    cfg_clear();
    uint8_t img[256];
    exp_build_id(&READER, img);
    sim_fprint_plugged(true);
    fake_exp_insert(img, NULL);
    evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, 1);
    pump();
    CHECK(fprint_present());
    CHECK(!fake_exp_powered()); /* only while it is needed */
    CHECK(!fprint_ready());
    CHECK(!fprint_usable()); /* no prints */
    CHECK_EQ(fprint_free_slot(), 0);

    /* Enrolling powers it, probes it, then takes two touches. */
    CHECK(fprint_enroll(0));
    run(300);
    CHECK(fake_exp_powered());
    CHECK(fprint_ready());
    CHECK_EQ(g_last_step, FPRINT_STEP_PLACE);
    script("finger", "smudge", NULL, NULL);
    run(400);
    CHECK_EQ(g_last_step, FPRINT_STEP_RETRY);
    script("finger", "none", NULL, NULL);
    run(400);
    script("finger", "3", NULL, NULL);
    run(400);
    CHECK_EQ(g_last_step, FPRINT_STEP_LIFT);
    script("finger", "none", NULL, NULL);
    run(400);
    CHECK_EQ(g_last_step, FPRINT_STEP_AGAIN);
    script("finger", "3", NULL, NULL);
    run(600);
    CHECK_EQ(g_last_step, FPRINT_STEP_DONE);
    script("finger", "none", NULL, NULL);
    run(400);
    CHECK_EQ(fprint_slots(), 1);
    CHECK(!fprint_enrolling());
    CHECK(!fake_exp_powered()); /* nothing more to do */
    script("slot", "0", "is", "3");

    /* Two different fingers: refused, nothing stored. */
    CHECK(fprint_enroll(1));
    run(300);
    touch("4");
    script("finger", "5", NULL, NULL);
    run(600);
    CHECK_EQ(g_last_step, FPRINT_STEP_FAILED);
    script("finger", "none", NULL, NULL);
    run(400);
    CHECK_EQ(fprint_slots(), 1);
    script("slot", "1", "is", "empty");

    /* Scanning: a known finger, then (once lifted) a wrong one; one attempt per touch. */
    CHECK(fprint_usable());
    memset(g_ev, 0, sizeof(g_ev));
    fprint_scan(true);
    run(300);
    script("finger", "3", NULL, NULL);
    run(1500); /* held on: still only one match */
    CHECK_EQ(g_ev[FPRINT_EV_MATCH - FPRINT_EV_CHANGED], 1);
    CHECK_EQ(g_last_slot, 0);
    script("led", "is", "on", "blue");
    script("finger", "none", NULL, NULL);
    run(400);
    for (int i = 1; i <= FPRINT_TRIES; i++) {
        touch("9");
        CHECK_EQ(g_ev[FPRINT_EV_NOMATCH - FPRINT_EV_CHANGED], i);
    }
    CHECK(fprint_locked_out());
    CHECK(!fprint_usable());
    CHECK_EQ(cfg_get_int("fp.tries", 0), FPRINT_TRIES); /* survives a restart */
    touch("3"); /* locked out: even the right finger does nothing */
    CHECK_EQ(g_ev[FPRINT_EV_MATCH - FPRINT_EV_CHANGED], 1);
    fprint_password_ok();
    CHECK(fprint_usable());
    touch("3");
    CHECK_EQ(g_ev[FPRINT_EV_MATCH - FPRINT_EV_CHANGED], 2);
    fprint_scan(false);
    run(100);
    CHECK(!fake_exp_powered());

    test_other_reader(img);

    /* Names */
    CHECK(!strcmp(fprint_name(0), "Finger 1"));
    fprint_set_name(0, "Right thumb");
    CHECK(!strcmp(fprint_name(0), "Right thumb"));

    /* Deleting */
    CHECK(fprint_delete(0));
    run(300);
    CHECK_EQ(fprint_slots(), 0);
    script("slot", "0", "is", "empty");
    CHECK(!fake_exp_powered());

    /* A reader that stops answering: given up after the resends, enrolling fails. */
    CHECK(fprint_enroll(2));
    run(300);
    script("silent", "on", NULL, NULL);
    run(FPRINT_ANSWER_MS * 5);
    CHECK_EQ(g_last_step, FPRINT_STEP_FAILED);
    CHECK(!fprint_ready());
    script("silent", "off", NULL, NULL);

    /* Unplugged */
    fake_exp_insert(NULL, NULL);
    sim_fprint_plugged(false);
    evt_post_ctl(EVT_EXP, HAL_EXP_EV_DETECT, 0);
    pump();
    run(10);
    CHECK(!fprint_present());
    CHECK(!fprint_enroll(0));
    CHECK(!fprint_usable());
}

int main(int argc, char **argv)
{
    test_data_setup(argc, argv);
    test_proto();
    test_service();
    TEST_MAIN_END();
}
