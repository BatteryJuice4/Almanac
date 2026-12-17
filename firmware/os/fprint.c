/*
 * fprint.c — the fingerprint reader (fprint.h, docs/fingerprint.md).
 */
#include "os/fprint.h"

#include <stdio.h>
#include <string.h>

#include "hal.h"
#include "os/cfg.h"
#include "os/crypto.h"
#include "os/sha256.h"
#include "os/part.h"
#include "os/seal.h"
#include "os/fp_proto.h"

#define TAG "fprint"

typedef enum {
    ST_OFF,    /* not powered, or not ours */
    ST_PROBE,  /* READ_SYS sent: is it there? */
    ST_KEY,    /* READ_PAD sent: is it the reader this device added its fingers to? */
    ST_INDEX,  /* READ_INDEX sent: which slots hold prints */
    ST_IDLE,   /* answering, nothing to do */
    ST_IMG,    /* GEN_IMG sent: is there a finger? */
    ST_TZ,     /* IMG2TZ sent */
    ST_SEARCH, /* SEARCH sent */
    ST_MODEL,  /* REG_MODEL sent */
    ST_STORE,  /* STORE sent */
    ST_DELETE, /* DELETE sent */
    ST_VERIFY, /* READ_PAD sent after a match: still that reader? */
    ST_WIPE,   /* pairing: DELETE of slots 0..FPRINT_SLOTS-1 sent */
    ST_PAIR,   /* pairing: WRITE_PAD sent, the new secret */
    ST_PAIRED, /* pairing: READ_PAD sent, to see that it was kept */
    ST_LED,    /* AURA_LED sent (its answer is not waited for long) */
} state_t;

typedef enum { JOB_NONE, JOB_SCAN, JOB_ENROLL } job_t;

static fp_rx_t s_rx;
static state_t s_st;
static job_t s_job;
static bool s_scan_wanted, s_powered_by_us;
static bool s_lift; /* waiting for the finger to go before the next attempt */
static int s_enroll_slot = -1, s_enroll_n; /* pictures taken: 0, then 1 */
static int s_delete_slot = -1;
static uint8_t s_last_cmd[FP_CONTENT_MAX];
static int s_last_len, s_resends;
static uint64_t s_sent_at;
static uint16_t s_lib = 0; /* the module's library size */
static int s_led = -1;     /* a light to set before the next command (packed), or -1 */

/* Whose reader it is. Another one may hold anybody's fingers, so it must not unlock. */
typedef enum { KEY_UNKNOWN, KEY_OURS, KEY_OTHER } key_t_;
static key_t_ s_key;
static int s_src = PDA_HERE_NO;         /* where the reader s_key is about is */
static uint8_t s_secret[FP_PAD_LEN];    /* the one being written (pairing only) */
static int s_match_slot;                /* the match waiting for ST_VERIFY */

static void post(uint16_t id, int value)
{
    evt_t e = {.type = EVT_EXP};
    e.ctl.id = id;
    e.ctl.value = (int16_t)value;
    evt_post(&e);
}

bool fprint_present(void)
{
    return part_src(PDA_FEAT_FINGERPRINT) != PDA_HERE_NO;
}

bool fprint_ready(void)
{
    return fprint_present() && s_st >= ST_IDLE;
}

uint16_t fprint_slots(void)
{
    return (uint16_t)cfg_get_int("fp.slots", 0);
}

int fprint_count(void)
{
    int n = 0;
    for (uint16_t s = fprint_slots(); s; s &= (uint16_t)(s - 1)) {
        n++;
    }
    return n;
}

/* Wrong fingers since the password. In the settings, so turning off and on (which
 * restarts the firmware) does not give more tries. */
static int tries(void)
{
    return cfg_get_int("fp.tries", 0);
}

static void set_tries(int n)
{
    if (n != tries()) {
        cfg_set_int("fp.tries", n);
    }
}

bool fprint_locked_out(void)
{
    return tries() >= FPRINT_TRIES;
}

bool fprint_usable(void)
{
    return fprint_present() && fprint_slots() != 0 && !fprint_locked_out() &&
           s_key != KEY_OTHER;
}

bool fprint_other(void)
{
    return fprint_present() && s_key == KEY_OTHER;
}

void fprint_password_ok(void)
{
    if (tries()) {
        set_tries(0);
        post(FPRINT_EV_CHANGED, 0);
    }
}

const char *fprint_name(int slot)
{
    static char def[FPRINT_NAME_MAX];
    char key[16];
    snprintf(key, sizeof(key), "fp.name.%d", slot);
    snprintf(def, sizeof(def), "Finger %d", slot + 1);
    return cfg_get_str(key, def);
}

void fprint_set_name(int slot, const char *name)
{
    char key[16];
    snprintf(key, sizeof(key), "fp.name.%d", slot);
    cfg_set_str(key, name);
}

int fprint_free_slot(void)
{
    uint16_t used = fprint_slots();
    for (int i = 0; i < FPRINT_SLOTS; i++) {
        if (!(used & (1u << i))) {
            return i;
        }
    }
    return -1;
}

/* ---- Talking to the module ---- */

static void send_cmd(state_t st, const uint8_t *c, int len)
{
    uint8_t f[FP_PACKET_MAX];
    int n = fp_build(FP_ADDR_DEFAULT, FP_PID_CMD, c, len, f);
    if (n > 0 && part_powered(PDA_FEAT_FINGERPRINT)) {
        part_uart_write(PDA_FEAT_FINGERPRINT, f, n);
    }
    memcpy(s_last_cmd, c, (size_t)len);
    s_last_len = len;
    s_st = st;
    s_sent_at = hal_time_ms();
}

static void cmd0(state_t st, uint8_t code)
{
    send_cmd(st, &code, 1);
}

static void led(int mode, int colour, int count)
{
    s_led = mode | colour << 4 | count << 8;
}

static void set_slots(uint16_t v);
static void job_changed(void);
static void enroll_step(fprint_step_t st);
static void enroll_end(void);

/* ---- Pairing: a random secret in the reader's notepad; only its hash is kept here ---- */

static uint8_t s_fkey[32]; /* from the secret, after a match (fprint_take_key) */
static bool s_fkey_ok;

static void key_of(const uint8_t *secret, uint8_t out[32])
{
    crypto_hmac_sha256(secret, FP_PAD_LEN, "almanac seal key", 16, out);
}

bool fprint_take_key(uint8_t out[32])
{
    if (s_fkey_ok) {
        memcpy(out, s_fkey, 32);
    }
    return s_fkey_ok;
}

void fprint_wrap_key(void)
{
    if (s_fkey_ok && seal_ready()) {
        seal_finger_paired(s_fkey);
    }
}

static void secret_hash(const uint8_t *secret, char out[33])
{
    sha256_t h;
    uint8_t d[32];
    sha256_init(&h);
    sha256_update(&h, secret, FP_PAD_LEN);
    sha256_final(&h, d);
    for (int i = 0; i < 16; i++) {
        snprintf(out + 2 * i, 3, "%02x", d[i]);
    }
}

static bool secret_ok(const fp_packet_t *p)
{
    char hex[33];
    if (p->content[0] != FP_OK || p->len < 1 + FP_PAD_LEN) {
        return false;
    }
    secret_hash(p->content + 1, hex);
    return !strcmp(hex, cfg_get_str("fp.pair", ""));
}

static void read_pad(state_t st)
{
    uint8_t c[2] = {FP_READ_PAD, FPRINT_PAD_PAGE};
    send_cmd(st, c, 2);
}

static void enroll_failed(void)
{
    led(FP_LED_FLASH, FP_LED_RED, 2);
    enroll_step(FPRINT_STEP_FAILED);
    s_st = ST_IDLE;
    enroll_end(); /* goes on with whatever is next */
}

static void not_ours(void)
{
    if (fprint_slots()) {
        LOG_W(TAG, "not the reader this device added its fingers to");
    }
    s_key = KEY_OTHER;
    if (s_job == JOB_SCAN) {
        led(FP_LED_OFF, FP_LED_BLUE, 0);
    }
    post(FPRINT_EV_CHANGED, 0);
}

/* The next thing to do once the module is idle: a light, a job's next step, or nothing. */
static void next(void)
{
    if (s_led >= 0) {
        uint8_t c[5] = {FP_AURA_LED, (uint8_t)(s_led & 15), 0x40, (uint8_t)(s_led >> 4 & 15),
                        (uint8_t)(s_led >> 8)};
        s_led = -1;
        send_cmd(ST_LED, c, 5);
        return;
    }
    if (s_delete_slot >= 0 && s_key != KEY_OURS) { /* that finger is not in this reader */
        s_delete_slot = -1;
        s_st = ST_IDLE;
        post(FPRINT_EV_CHANGED, 0);
        job_changed();
        return;
    }
    if (s_job == JOB_ENROLL && s_key != KEY_OURS) {
        if (fprint_slots()) { /* the caller asks the user first (fprint_forget) */
            enroll_failed();
            return;
        }
        /* Its fingers go: whoever had it may have left theirs. */
        uint8_t c[5] = {FP_DELETE, 0, 0, 0, FPRINT_SLOTS};
        send_cmd(ST_WIPE, c, 5);
        return;
    }
    if (s_job == JOB_SCAN && s_key != KEY_OURS) {
        s_st = ST_IDLE;
        return;
    }
    if (s_delete_slot >= 0) {
        uint8_t c[5] = {FP_DELETE, 0, 0, 0, 1};
        fp_put16(c + 1, (uint16_t)s_delete_slot);
        send_cmd(ST_DELETE, c, 5);
        return;
    }
    if (s_job != JOB_NONE) {
        cmd0(ST_IMG, FP_GEN_IMG); /* look for a finger (or wait for it to go) */
        return;
    }
    s_st = ST_IDLE;
}

static void set_slots(uint16_t v)
{
    if (v != fprint_slots()) {
        cfg_set_int("fp.slots", v);
    }
}

static void read_index(void)
{
    uint8_t c[2] = {FP_READ_INDEX, 0};
    send_cmd(ST_INDEX, c, 2);
}

static void want_power(bool on)
{
    if (on && !s_powered_by_us) {
        s_powered_by_us = true;
        part_keep_on(PDA_FEAT_FINGERPRINT, true); /* EXP_EV_READY follows if this turns it on */
    } else if (!on && s_powered_by_us) {
        s_powered_by_us = false;
        part_keep_on(PDA_FEAT_FINGERPRINT, false);
    }
}

static void job_changed(void)
{
    want_power(s_job != JOB_NONE || s_delete_slot >= 0);
    if (s_st == ST_IDLE) {
        next();
    }
}

void fprint_scan(bool on)
{
    s_scan_wanted = on;
    if (on && s_job == JOB_NONE && fprint_present()) {
        s_job = JOB_SCAN;
        s_lift = false;
        led(FP_LED_BREATHE, FP_LED_BLUE, 0);
        job_changed();
    } else if (!on && s_job == JOB_SCAN) {
        s_job = JOB_NONE;
        led(FP_LED_OFF, FP_LED_BLUE, 0);
        job_changed();
    }
}

bool fprint_enroll(int slot)
{
    if (!fprint_present() || slot < 0 || slot >= FPRINT_SLOTS || s_job == JOB_ENROLL) {
        return false;
    }
    s_job = JOB_ENROLL;
    s_enroll_slot = slot;
    s_enroll_n = 0;
    s_lift = false;
    led(FP_LED_BREATHE, FP_LED_PURPLE, 0);
    job_changed();
    post(FPRINT_EV_ENROLL, FPRINT_STEP_PLACE);
    return true;
}

static void enroll_end(void)
{
    s_job = s_scan_wanted ? JOB_SCAN : JOB_NONE;
    s_enroll_slot = -1;
    s_lift = true; /* the finger is probably still there */
    job_changed();
}

void fprint_cancel(void)
{
    if (s_job == JOB_ENROLL) {
        led(FP_LED_OFF, FP_LED_PURPLE, 0);
        enroll_end();
    }
}

bool fprint_enrolling(void)
{
    return s_job == JOB_ENROLL;
}

void fprint_forget(void)
{
    seal_finger_forget();
    crypto_wipe(s_fkey, sizeof(s_fkey));
    s_fkey_ok = false;
    set_slots(0);
    cfg_set_str("fp.pair", "");
    if (s_key == KEY_OURS) {
        s_key = KEY_OTHER;
    }
}

bool fprint_delete(int slot)
{
    if (!fprint_present() || s_key == KEY_OTHER || slot < 0 || slot >= FPRINT_SLOTS) {
        return false;
    }
    s_delete_slot = slot;
    job_changed();
    return true;
}

/* ---- Answers ---- */

static void enroll_step(fprint_step_t st)
{
    post(FPRINT_EV_ENROLL, st);
}

static void answer(const fp_packet_t *p)
{
    if (p->pid == 0) { /* the module (re)started */
        if (s_st == ST_PROBE || s_st == ST_OFF) {
            cmd0(ST_PROBE, FP_READ_SYS);
        }
        return;
    }
    if (p->pid != FP_PID_ACK || p->len < 1) {
        return;
    }
    uint8_t code = p->content[0];
    state_t st = s_st;
    s_resends = 0;
    switch (st) {
    case ST_PROBE:
        if (code == FP_OK && p->len >= 17) {
            s_lib = fp_get16(p->content + 1 + 4);
            LOG_I(TAG, "reader answers: library of %u", s_lib);
            read_pad(ST_KEY);
        }
        return;
    case ST_KEY:
        if (secret_ok(p)) {
            s_key = KEY_OURS;
            read_index();
            return;
        }
        s_st = ST_IDLE;
        not_ours();
        next();
        return;
    case ST_VERIFY: /* a match counts only from our own reader */
        if (!secret_ok(p)) {
            not_ours();
            next();
            return;
        }
        key_of(p->content + 1, s_fkey); /* encrypted records: this reader's copy of the key */
        s_fkey_ok = true;
        if (seal_ready() && !seal_has_finger()) {
            seal_finger_paired(s_fkey);
        }
        if (s_job == JOB_SCAN && !fprint_locked_out()) {
            set_tries(0);
            led(FP_LED_ON, FP_LED_BLUE, 0);
            post(FPRINT_EV_MATCH, s_match_slot);
        }
        next();
        return;
    case ST_WIPE: {
        if (code != FP_OK) {
            enroll_failed();
            return;
        }
        uint8_t c[2 + FP_PAD_LEN] = {FP_WRITE_PAD, FPRINT_PAD_PAGE};
        crypto_random(s_secret, sizeof(s_secret));
        memcpy(c + 2, s_secret, sizeof(s_secret));
        send_cmd(ST_PAIR, c, sizeof(c));
        return;
    }
    case ST_PAIR:
        if (code != FP_OK) { /* a reader without a notepad can't be told from another */
            enroll_failed();
            return;
        }
        read_pad(ST_PAIRED);
        return;
    case ST_PAIRED: {
        char hex[33];
        secret_hash(s_secret, hex);
        key_of(s_secret, s_fkey);
        s_fkey_ok = true;
        seal_finger_paired(s_fkey); /* a new reader: the old one's copy goes */
        memset(s_secret, 0, sizeof(s_secret));
        memset(s_last_cmd, 0, sizeof(s_last_cmd));
        if (!cfg_set_str("fp.pair", hex) || !secret_ok(p)) {
            enroll_failed();
            return;
        }
        cfg_save();
        s_key = KEY_OURS;
        LOG_I(TAG, "reader paired");
        next();
        return;
    }
    case ST_INDEX:
        if (code == FP_OK && p->len >= 33) {
            uint16_t v = (uint16_t)(p->content[1] | p->content[2] << 8);
            set_slots(v & fprint_slots()); /* never one this device did not add */
        }
        s_st = ST_IDLE;
        post(FPRINT_EV_CHANGED, 0);
        next();
        return;
    case ST_LED:
        next();
        return;
    case ST_DELETE:
        if (code == FP_OK) {
            set_slots((uint16_t)(fprint_slots() & ~(1u << s_delete_slot)));
            LOG_I(TAG, "slot %d deleted", s_delete_slot);
        }
        s_delete_slot = -1;
        job_changed();
        post(FPRINT_EV_CHANGED, 0);
        if (s_st == ST_DELETE) {
            next();
        }
        return;
    case ST_IMG:
        if (s_lift) { /* waiting for the finger to go */
            if (code == FP_E_NO_FINGER) {
                s_lift = false;
                if (s_job == JOB_ENROLL && s_enroll_n == 1) {
                    enroll_step(FPRINT_STEP_AGAIN);
                }
            }
            next();
            return;
        }
        if (code == FP_OK) {
            uint8_t c[2] = {FP_IMG2TZ, (uint8_t)(s_job == JOB_ENROLL ? s_enroll_n + 1 : 1)};
            send_cmd(ST_TZ, c, 2);
        } else {
            next(); /* no finger yet */
        }
        return;
    case ST_TZ:
        if (code != FP_OK) { /* a smudge: try again */
            if (s_job == JOB_ENROLL) {
                enroll_step(FPRINT_STEP_RETRY);
            }
            s_lift = true;
            next();
        } else if (s_job == JOB_ENROLL && s_enroll_n == 0) {
            s_enroll_n = 1;
            s_lift = true;
            enroll_step(FPRINT_STEP_LIFT);
            next();
        } else if (s_job == JOB_ENROLL) {
            cmd0(ST_MODEL, FP_REG_MODEL);
        } else if (s_job == JOB_SCAN) {
            uint8_t c[6] = {FP_SEARCH, 1, 0, 0, 0, FPRINT_SLOTS};
            send_cmd(ST_SEARCH, c, 6);
        } else {
            next();
        }
        return;
    case ST_SEARCH:
        s_lift = true; /* one attempt per touch */
        if (code == FP_OK && p->len >= 5 && s_job == JOB_SCAN && !fprint_locked_out()) {
            int slot = fp_get16(p->content + 1);
            if (slot < FPRINT_SLOTS && (fprint_slots() & (1u << slot))) {
                s_match_slot = slot;
                read_pad(ST_VERIFY);
                return;
            }
        }
        if (s_job == JOB_SCAN && (code == FP_E_NOT_FOUND || code == FP_OK)) {
            int n = tries() + 1;
            set_tries(n);
            led(FP_LED_FLASH, FP_LED_RED, 2);
            LOG_I(TAG, "finger not recognised (%d of %d)", n, FPRINT_TRIES);
            post(FPRINT_EV_NOMATCH, n);
            if (fprint_locked_out()) {
                post(FPRINT_EV_CHANGED, 0);
            }
        }
        next();
        return;
    case ST_MODEL:
        if (code != FP_OK) {
            led(FP_LED_FLASH, FP_LED_RED, 2);
            enroll_step(FPRINT_STEP_FAILED);
            enroll_end();
            if (s_st == ST_MODEL) {
                next();
            }
            return;
        }
        {
            uint8_t c[4] = {FP_STORE, 1, 0, 0};
            fp_put16(c + 2, (uint16_t)s_enroll_slot);
            send_cmd(ST_STORE, c, 4);
        }
        return;
    case ST_STORE:
        if (code == FP_OK) {
            set_slots((uint16_t)(fprint_slots() | 1u << s_enroll_slot));
            LOG_I(TAG, "slot %d enrolled", s_enroll_slot);
            led(FP_LED_ON, FP_LED_BLUE, 0);
            enroll_step(FPRINT_STEP_DONE);
            post(FPRINT_EV_CHANGED, 0);
        } else {
            led(FP_LED_FLASH, FP_LED_RED, 2);
            enroll_step(FPRINT_STEP_FAILED);
        }
        enroll_end();
        if (s_st == ST_STORE) {
            next();
        }
        return;
    default:
        return;
    }
}

static void read_uart(void)
{
    uint8_t buf[64];
    int n;
    while ((n = part_uart_read(PDA_FEAT_FINGERPRINT, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n; i++) {
            if (fp_rx_byte(&s_rx, buf[i])) {
                answer(&s_rx.p);
            }
        }
    }
}

bool fprint_handle(const evt_t *e)
{
    if (!part_news(e)) {
        return false;
    }
    if (part_event(e, PDA_FEAT_FINGERPRINT) == EXP_EV_REMOVED) {
        s_key = KEY_UNKNOWN; /* the next one may be any */
        if (s_st != ST_OFF) {
            LOG_I(TAG, "reader taken out");
            s_st = ST_OFF;
            s_job = JOB_NONE;
            s_delete_slot = -1;
            s_powered_by_us = false; /* exp forgets keep_on with the module */
            post(FPRINT_EV_CHANGED, 0);
        }
        return false;
    }
    if (!fprint_present()) {
        return false;
    }
    switch (part_event(e, PDA_FEAT_FINGERPRINT)) {
    case EXP_EV_READY:
        fp_rx_init(&s_rx, FP_ADDR_DEFAULT);
        s_resends = 0;
        if (part_src(PDA_FEAT_FINGERPRINT) != s_src) { /* built in or module: another reader */
            s_src = part_src(PDA_FEAT_FINGERPRINT);
            s_key = KEY_UNKNOWN;
        }
        if (part_powered(PDA_FEAT_FINGERPRINT)) {
            cmd0(ST_PROBE, FP_READ_SYS); /* again if it is still starting (fprint_tick) */
        }
        if (s_scan_wanted && s_job == JOB_NONE) {
            fprint_scan(true);
        }
        return false;
    case HAL_EXP_EV_UART:
        read_uart();
        return true;
    default:
        return false;
    }
}

int32_t fprint_wait_ms(void)
{
    if (s_st == ST_OFF || s_st == ST_IDLE || !fprint_present() || !part_powered(PDA_FEAT_FINGERPRINT)) {
        return -1;
    }
    uint64_t due = s_sent_at + FPRINT_ANSWER_MS, now = hal_time_ms();
    return now >= due ? 0 : (int32_t)(due - now);
}

void fprint_tick(void)
{
    if (fprint_wait_ms() != 0) {
        return;
    }
    if (s_st == ST_LED) { /* not every module has the light: go on */
        next();
        return;
    }
    if (++s_resends <= 3) {
        send_cmd(s_st, s_last_cmd, s_last_len);
        return;
    }
    LOG_W(TAG, "the reader does not answer");
    s_resends = 0;
    bool was_ready = s_st >= ST_IDLE;
    if (s_job == JOB_ENROLL) {
        enroll_step(FPRINT_STEP_FAILED);
        enroll_end();
    }
    s_st = ST_OFF;
    if (was_ready) {
        post(FPRINT_EV_CHANGED, 0);
    }
}
