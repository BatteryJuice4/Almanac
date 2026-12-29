/*
 * call.c — voice calls (call.h) with the SIMCom A7670's commands: ATD<number>;, ATA, AT+CHUP,
 * AT+VTS (tones), AT+CMUT, AT+CSDVC (1 earpiece, 3 speakerphone), AT+CLVL (0-5), all from its AT
 * manual and 3GPP TS 27.007; untested on a real modem.
 *
 * The call's state comes from +CLCC lines, which the modem sends by itself at each change
 * (AT+CLCC=1) and which are asked for every POLL_MS too, so a lost line can't leave a call showing
 * that is over.
 */
#include "os/call.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/air.h"
#include "os/cell.h"
#include "os/cfg.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/media.h"
#include "os/notify.h"
#include "os/os.h"
#include "os/sounds.h"
#include "os/tr.h"
#include "pda.h"
#include "ui/toast.h"

#define TAG "call"

#define POLL_MS     5000
#define MODEM_MS    60000 /* an emergency call waits this long for the modem to start */
#define VM_FLAG     "call.vmwait"
#define VM_NUMBER   "call.vmail"
#define VOLUME      "call.volume"
#define LINE_MAX    512

static struct {
    call_state_t state;
    int idx; /* the modem's number for it, 0 = not known yet */
    bool out, answered, speaker, muted, we_ended, declined, silent;
    bool wait_modem; /* dial once the modem answers */
    char num[SMS_NUM_MAX], name[CALL_NAME_MAX];
    int64_t when;     /* RTC, for the list */
    uint64_t begun;   /* hal_time_ms() */
    uint64_t talking; /* since */
    uint64_t ended;
    uint64_t poll;
    const char *why; /* how it ended */
    bool asked, seen; /* AT+CLCC is out; the call was in the answer */
    bool screen;      /* the call screen should be open */
    bool music;       /* paused for the call */
} C;

/* Somebody else ringing meanwhile */
static struct {
    int idx; /* 0: nobody */
    bool seen;
    char num[SMS_NUM_MAX], name[CALL_NAME_MAX];
    int64_t when;
    uint64_t left; /* when the last one gave up */
} W;

static bool s_in_screen;
static uint32_t s_version = 1;
static char s_sim_vm[SMS_NUM_MAX];
static bool (*s_screen)(void);
static bool (*s_names)(const char *, char *, int);
static bool (*s_here)(char *, int);

void call_set_screen(bool (*fn)(void)) { s_screen = fn; }
void call_set_names(bool (*fn)(const char *, char *, int)) { s_names = fn; }
void call_set_here(bool (*fn)(char *, int)) { s_here = fn; }

void call_init(void)
{
    memset(&C, 0, sizeof(C));
    memset(&W, 0, sizeof(W));
    s_in_screen = false;
    s_here = NULL;
    s_sim_vm[0] = '\0';
}

bool call_can(void)
{
    return hal_keypad() == HAL_KEYPAD_PHONE && cell_present();
}

call_state_t call_state(void)
{
    return C.state;
}

bool call_busy(void)
{
    return C.state != CALL_NONE && C.state != CALL_ENDED;
}

bool call_ringing(void)
{
    return C.state == CALL_INCOMING;
}

const char *call_number(void)
{
    return C.num;
}

const char *call_who(void)
{
    return C.name[0] ? C.name : C.num[0] ? C.num : tr("Unknown number");
}

const char *call_waiting(void)
{
    return !W.idx ? NULL : W.name[0] ? W.name : W.num[0] ? W.num : tr("Unknown number");
}

int call_volume(void)
{
    return (int)cfg_get_int(VOLUME, 4);
}

int call_secs(void)
{
    if (!C.answered) {
        return 0;
    }
    uint64_t to = C.state == CALL_ENDED ? C.ended : hal_time_ms();
    return (int)((to - C.talking) / 1000);
}

const char *call_status(void)
{
    static char t[16];
    switch (C.state) {
    case CALL_DIALING:
        return C.wait_modem ? tr("Starting the modem...") : tr("Calling...");
    case CALL_ALERTING:
        return tr("Ringing...");
    case CALL_INCOMING:
        return tr("Incoming call");
    case CALL_ACTIVE: {
        unsigned s = (unsigned)call_secs();
        if (s >= 3600) {
            snprintf(t, sizeof(t), "%u:%02u:%02u", s / 3600 % 1000, s / 60 % 60, s % 60);
        } else {
            snprintf(t, sizeof(t), "%u:%02u", s / 60, s % 60);
        }
        return t;
    }
    case CALL_ENDED:
        return tr(C.why ? C.why : "Call ended");
    default:
        return "";
    }
}

static void name_of(const char *num, char *out)
{
    out[0] = '\0';
    if (num[0] && s_names) {
        s_names(num, out, CALL_NAME_MAX);
    }
}

/* ---- The list ---- */

uint32_t call_log_version(void)
{
    return s_version;
}

static const char *const k_kind[] = {"out", "in", "missed", "declined"};

static bool parse(const char *line, call_rec_t *r)
{
    json_t j;
    char key[12], kind[12] = "";
    uint32_t t = 0;
    memset(r, 0, sizeof(*r));
    json_init(&j, line, strlen(line));
    if (!json_obj_begin(&j)) {
        return false;
    }
    while (json_obj_key(&j, key, sizeof(key))) {
        if (!strcmp(key, "num")) {
            json_get_str(&j, r->num, sizeof(r->num));
        } else if (!strcmp(key, "name")) {
            json_get_str(&j, r->name, sizeof(r->name));
        } else if (!strcmp(key, "kind")) {
            json_get_str(&j, kind, sizeof(kind));
        } else if (!strcmp(key, "time")) {
            json_get_u32(&j, &t);
        } else if (!strcmp(key, "secs")) {
            json_get_int(&j, &r->secs);
        } else {
            json_skip(&j);
        }
    }
    for (int i = 0; i < 4; i++) {
        r->kind = !strcmp(kind, k_kind[i]) ? (uint8_t)i : r->kind;
    }
    r->time = t;
    return kind[0] != '\0'; /* (no time: the clock was never set) */
}

/* The list again without what `drop` says; keep_from: only bytes from there on. */
static void rewrite(const call_rec_t *drop, uint32_t keep_from)
{
    fs_reader_t r;
    fs_writer_t w;
    if (fs_reader_open(&r, CALL_LOG) < 0) {
        return;
    }
    if (fs_writer_open(&w, CALL_LOG) < 0) {
        fs_reader_close(&r);
        return;
    }
    char line[LINE_MAX];
    bool gone = false;
    for (;;) {
        uint32_t at = fs_reader_tell(&r);
        int n = fs_reader_line(&r, line, sizeof(line));
        if (n < 0) {
            break;
        }
        call_rec_t c;
        if (at < keep_from) {
            continue;
        }
        if (drop && !gone && parse(line, &c) && c.time == drop->time && !strcmp(c.num, drop->num)) {
            gone = true;
            continue;
        }
        fs_writer_put(&w, line, n);
        fs_writer_put(&w, "\n", 1);
    }
    fs_reader_close(&r);
    fs_writer_commit(&w);
}

void call_log_remove(const call_rec_t *r)
{
    if (r) {
        rewrite(r, 0);
    } else {
        hal_fs_remove(CALL_LOG);
    }
    s_version++;
}

int call_log_read(call_rec_t *out, int cap)
{
    fs_reader_t r;
    char line[LINE_MAX];
    int n = 0;
    if (cap <= 0 || fs_reader_open(&r, CALL_LOG) < 0) {
        return 0;
    }
    /* a ring of the last `cap`, then turned round */
    while (fs_reader_line(&r, line, sizeof(line)) >= 0) {
        if (parse(line, &out[n % cap])) {
            n++;
        }
    }
    fs_reader_close(&r);
    int have = n < cap ? n : cap;
    if (n > cap) { /* oldest first */
        int by = n % cap;
        for (int k = 0; k < by; k++) {
            call_rec_t first = out[0];
            memmove(out, out + 1, (size_t)(cap - 1) * sizeof(*out));
            out[cap - 1] = first;
        }
    }
    for (int i = 0; i < have / 2; i++) {
        call_rec_t t = out[i];
        out[i] = out[have - 1 - i];
        out[have - 1 - i] = t;
    }
    return have;
}

static void put_str(char *b, int cap, int *n, const char *key, const char *s)
{
    *n += snprintf(b + *n, (size_t)(cap - *n), "\"%s\":\"", key);
    for (; *s && *n < cap - 12; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            b[(*n)++] = '\\';
        }
        b[(*n)++] = c < 0x20 ? ' ' : (char)c;
    }
    b[(*n)++] = '"';
    b[(*n)++] = ',';
    b[*n] = '\0';
}

static void note(int kind, const char *num, const char *name, int64_t when, int secs)
{
    char b[320];
    int n = 1;
    b[0] = '{';
    put_str(b, sizeof(b), &n, "num", num);
    if (name[0]) {
        put_str(b, sizeof(b), &n, "name", name);
    }
    n += snprintf(b + n, sizeof(b) - (size_t)n, "\"time\":%lld,\"kind\":\"%s\"", (long long)when,
                  k_kind[kind]);
    if (secs > 0) {
        n += snprintf(b + n, sizeof(b) - (size_t)n, ",\"secs\":%d", secs);
    }
    n += snprintf(b + n, sizeof(b) - (size_t)n, "}\n");
    fs_mkdirs(CALL_DIR);
    int fd = hal_fs_open(CALL_LOG, HAL_FS_WRITE | HAL_FS_APPEND);
    if (fd < 0) {
        LOG_W(TAG, "the call is not in the list: %d", fd);
    } else {
        hal_fs_write(fd, b, n);
        hal_fs_close(fd);
        hal_fs_entry_t e;
        if (hal_fs_stat(CALL_LOG, &e) >= 0 && e.size > CALL_LOG_MAX) {
            rewrite(NULL, (uint32_t)e.size / 2);
        }
    }
    s_version++;
    if (kind == CALL_K_MISSED) {
        char t[64];
        snprintf(t, sizeof(t), tr("Missed call: %.40s"),
                 name[0] ? name : num[0] ? num : tr("Unknown number"));
        notify_post("calls", t, num);
    }
}

/* ---- Beginning and ending ---- */

static void ring(bool on)
{
    snd_ring(on);
}

static void begin(call_state_t st, bool out, const char *num, int idx)
{
    memset(&C, 0, sizeof(C));
    C.state = st;
    C.out = out;
    C.idx = idx;
    C.when = hal_rtc_get();
    C.begun = hal_time_ms();
    C.poll = C.begun + POLL_MS;
    C.screen = true;
    snprintf(C.num, sizeof(C.num), "%s", num);
    if (media_playing()) {
        media_pause();
        C.music = true;
    }
    if (!out) {
        snd_ring_from(C.num); /* the contact's ringtone (os/alertsnd.h); the name after */
    }
    name_of(C.num, C.name);
    os_activity();
    LOG_I(TAG, "%s %s", out ? "calling" : "call from", C.num[0] ? C.num : "?");
    evt_post_simple(EVT_NOTIFY); /* the lid and the status line follow; the screen opens */
}

static void over(const char *why)
{
    if (!call_busy()) {
        return;
    }
    ring(false);
    C.ended = hal_time_ms();
    int secs = call_secs();
    int kind = C.out ? CALL_K_OUT : C.answered ? CALL_K_IN : C.declined ? CALL_K_DECLINED : CALL_K_MISSED;
    C.state = CALL_ENDED;
    C.why = C.answered || C.we_ended || !C.out ? "Call ended" : why;
    LOG_I(TAG, "%s after %d s", why, secs);
    note(kind, C.num, C.name, C.when, secs);
    if (C.speaker) { /* the next call starts at the ear */
        cell_at("AT+CSDVC=1");
    }
    if (C.muted) {
        cell_at("AT+CMUT=0");
    }
    if (C.music) {
        media_resume();
    }
    if (kind == CALL_K_MISSED) {
        C.state = CALL_NONE; /* nothing to show: the list and the notification say it */
    }
    evt_post_simple(EVT_NOTIFY);
}

static void waiting_over(void)
{
    if (W.idx) {
        W.idx = 0;
        W.left = hal_time_ms();
        note(CALL_K_MISSED, W.num, W.name, W.when, 0);
    }
}

static void talking(void)
{
    if (!C.answered) {
        ring(false);
        C.answered = true;
        C.talking = hal_time_ms();
        char c[16];
        snprintf(c, sizeof(c), "AT+CLVL=%d", call_volume());
        cell_at(c);
    }
    C.state = CALL_ACTIVE;
    evt_post_simple(EVT_NOTIFY);
}

/* ---- What the user does ---- */

static void number_clean(const char *in, char *out, int cap)
{
    int n = 0;
    for (; *in && n < cap - 1; in++) {
        if ((*in >= '0' && *in <= '9') || *in == '*' || *in == '#' || (*in == '+' && n == 0)) {
            out[n++] = *in;
        }
    }
    out[n] = '\0';
}

bool call_is_emergency(const char *number)
{
    /* 3GPP TS 22.101, 10.1: what a phone without a SIM takes for emergency calls */
    static const char *const k[] = {"112", "911", "000", "08", "110", "999", "118", "119"};
    char n[SMS_NUM_MAX];
    number_clean(number, n, sizeof(n));
    for (unsigned i = 0; i < sizeof(k) / sizeof(k[0]); i++) {
        if (!strcmp(n, k[i])) {
            return true;
        }
    }
    return false;
}

static bool modem_awake(void)
{
    cell_state_t s = cell_state();
    return s >= CELL_NO_SIM && s <= CELL_READY;
}

static void dial_now(void)
{
    char c[SMS_NUM_MAX + 8];
    C.wait_modem = false;
    snprintf(c, sizeof(c), "ATD%s;", C.num);
    cell_at(c);
}

const char *call_dial(const char *number)
{
    char n[SMS_NUM_MAX];
    number_clean(number, n, sizeof(n));
    bool sos = call_is_emergency(n);
    if (!call_can()) {
        return "This device can't make calls.";
    }
    if (call_busy()) {
        return "There is a call already.";
    }
    if (!n[0] || !strcmp(n, "+")) {
        return "Write a phone number.";
    }
    if (n[0] == '*' || n[0] == '#' || strchr(n, '#')) {
        return "Codes with * and # can't be sent yet.";
    }
    if (!sos) {
        if (air_on()) {
            return "Airplane mode is on.";
        }
        if (cell_state() != CELL_READY) {
            return cell_state_text();
        }
    }
    begin(CALL_DIALING, true, n, 0);
    if (modem_awake()) {
        dial_now();
        return NULL;
    }
    C.wait_modem = true; /* an emergency: whatever was turned off goes on */
    if (air_on()) {
        air_set(false);
    }
    if (!cell_on() || cell_state() == CELL_FAILED) {
        cell_set_on(true);
    }
    return NULL;
}

void call_answer(void)
{
    if (C.state == CALL_INCOMING) {
        ring(false);
        C.screen = true;
        cell_at("ATA");
    }
}

void call_hangup(void)
{
    if (!call_busy()) {
        return;
    }
    bool sent = !C.wait_modem;
    C.we_ended = true;
    C.declined = C.state == CALL_INCOMING;
    over("Call ended");
    if (sent) {
        cell_at("AT+CHUP");
    }
}

void call_silence(void)
{
    if (C.state == CALL_INCOMING && !C.silent) {
        C.silent = true;
        ring(false);
    }
}

void call_tone(char c)
{
    if (C.state == CALL_ACTIVE && c && strchr("0123456789*#", c)) {
        char b[16];
        snprintf(b, sizeof(b), "AT+VTS=\"%c\"", c);
        cell_at(b);
    }
}

bool call_speaker(void)
{
    return C.speaker;
}

void call_set_speaker(bool on)
{
    if (call_busy() && on != C.speaker) {
        C.speaker = on;
        cell_at(on ? "AT+CSDVC=3" : "AT+CSDVC=1");
    }
}

bool call_muted(void)
{
    return C.muted;
}

void call_set_muted(bool on)
{
    if (C.state == CALL_ACTIVE && on != C.muted) {
        C.muted = on;
        cell_at(on ? "AT+CMUT=1" : "AT+CMUT=0");
    }
}

/* ---- Voicemail ---- */

int call_vm_waiting(void)
{
    return (int)cfg_get_int(VM_FLAG, 0);
}

void call_vm_number(char *out, int cap)
{
    const char *own = cfg_get_str(VM_NUMBER, "");
    snprintf(out, (size_t)cap, "%s", own[0] ? own : s_sim_vm);
}

void call_set_vm_number(const char *number)
{
    char n[SMS_NUM_MAX];
    number_clean(number, n, sizeof(n));
    cfg_set_str(VM_NUMBER, n);
}

void call_sim_vm_number(const char *number)
{
    number_clean(number, s_sim_vm, sizeof(s_sim_vm));
}

void call_voicemail(int count)
{
    int had = call_vm_waiting();
    if (count == had) {
        return;
    }
    cfg_set_int(VM_FLAG, count);
    cfg_save();
    s_version++;
    if (count > had) {
        notify_post("calls", tr("New voicemail"), tr("Hold 1 in Calls to hear it."));
        snd_notify("calls", NULL);
    }
    evt_post_simple(EVT_NOTIFY);
}

/* ---- The modem's side ---- */

static const char *field(const char *p, int which)
{
    for (; p && which > 0; which--) {
        p = strchr(p, ',');
        p = p ? p + 1 : NULL;
    }
    return p;
}

/* +CLCC: index,direction,state,mode,multiparty[,"number",type] */
static void clcc(const char *p)
{
    const char *f[4], *q = strchr(p, '"');
    for (int i = 0; i < 4; i++) {
        f[i] = field(p, i);
        if (!f[i]) {
            return;
        }
    }
    int idx = atoi(f[0]), st = atoi(f[2]);
    if (atoi(f[3]) != 0) {
        return; /* a data call */
    }
    char num[SMS_NUM_MAX] = "";
    if (q) {
        int n = (int)strcspn(q + 1, "\"");
        snprintf(num, sizeof(num), "%.*s", n, q + 1);
    }
    if (W.idx && idx == W.idx) {
        W.seen = true;
        if (st == 6) {
            waiting_over();
            return;
        }
        if (call_busy()) {
            return;
        }
        W.idx = 0; /* the first call is over: this one rings now, or was taken */
    }
    if (!call_busy()) {
        if (st == 6) {
            return;
        }
        if (C.state == CALL_ENDED && idx == C.idx && hal_time_ms() < C.ended + 2000) {
            return; /* the last word of a call hung up here */
        }
        bool in = atoi(f[1]) == 1;
        begin(st == 4 || st == 5 ? CALL_INCOMING : st == 3 ? CALL_ALERTING : CALL_DIALING, !in, num, idx);
        if (st == 0 || st == 1) { /* it was going on before the OS started */
            talking();
        }
        C.seen = true;
        return;
    }
    if (C.idx && idx != C.idx) {
        if (st == 4 || st == 5) {
            W.idx = idx;
            W.seen = true;
            W.when = hal_rtc_get();
            snprintf(W.num, sizeof(W.num), "%s", num);
            name_of(W.num, W.name);
            evt_post_simple(EVT_NOTIFY); /* the screen says so */
        }
        return;
    }
    C.idx = idx;
    C.seen = true;
    switch (st) {
    case 0:
    case 1:
        talking();
        break;
    case 3:
        if (C.state == CALL_DIALING) {
            C.state = CALL_ALERTING;
            evt_post_simple(EVT_NOTIFY);
        }
        break;
    case 6:
        over("No answer");
        break;
    default:
        break;
    }
}

bool call_line(const char *l)
{
    if (!strncmp(l, "+CLCC:", 6)) {
        clcc(l + 6);
    } else if (!strcmp(l, "RING") || !strncmp(l, "+CRING", 6)) {
        if (!call_busy() && !C.asked) {
            C.asked = true;
            cell_at("AT+CLCC"); /* who it is */
        }
    } else if (!strcmp(l, "BUSY")) {
        if (C.state == CALL_ENDED && C.out && !C.answered && !C.we_ended) {
            C.why = "Busy"; /* +CLCC said only that it is over */
            evt_post_simple(EVT_NOTIFY);
        }
        over("Busy");
    } else if (!strcmp(l, "NO ANSWER")) {
        over("No answer");
    } else if (!strcmp(l, "NO CARRIER") || !strncmp(l, "VOICE CALL: END", 15)) {
        if (W.idx || (W.left && hal_time_ms() < W.left + 2000)) {
            C.poll = hal_time_ms(); /* which of the two? Ask */
        } else if (!C.wait_modem) {
            over("Call ended");
        }
    } else if (strncmp(l, "VOICE CALL", 10)) {
        return false;
    }
    return true;
}

void call_at_done(const char *cmd, bool ok)
{
    if (!strcmp(cmd, "AT+CLCC")) {
        C.asked = false;
        if (ok && call_busy() && !C.seen && !C.wait_modem && hal_time_ms() > C.begun + 3000) {
            over("Call ended"); /* the modem has no such call */
        }
        if (ok && W.idx && !W.seen) {
            waiting_over();
        }
    } else if (!ok && !strncmp(cmd, "ATD", 3)) {
        over("The call didn't go through");
    } else if (!ok && !strcmp(cmd, "ATA") && C.state == CALL_INCOMING) {
        C.poll = hal_time_ms(); /* gone already? */
    }
}

void call_modem_gone(void)
{
    C.asked = false;
    W.idx = 0;
    if (!C.wait_modem) {
        C.speaker = C.muted = false; /* it forgets them too */
        over("Call ended");
    }
}

/* ---- The OS's side ---- */

int32_t call_wait_ms(void)
{
    uint64_t now = hal_time_ms(), due;
    if (C.state == CALL_ENDED) {
        due = C.ended + CALL_ENDED_MS;
    } else if (C.state == CALL_NONE) {
        return -1;
    } else {
        due = C.wait_modem && !modem_awake() ? C.begun + MODEM_MS : C.poll;
    }
    return now >= due ? 0 : (int32_t)(due - now);
}

void call_tick(void)
{
    if (C.state == CALL_NONE) {
        return;
    }
    uint64_t now = hal_time_ms();
    if (C.state == CALL_ENDED) {
        if (now >= C.ended + CALL_ENDED_MS) {
            C.state = CALL_NONE;
            C.screen = false;
        }
        return;
    }
    if (C.wait_modem) {
        if (modem_awake()) {
            dial_now();
            C.begun = now;
            C.poll = now + POLL_MS;
        } else if (now >= C.begun + MODEM_MS) {
            over("The modem does not answer");
        }
        return;
    }
    if (now >= C.poll) {
        C.poll = now + POLL_MS;
        if (!C.asked) {
            C.asked = true;
            C.seen = W.seen = false;
            cell_at("AT+CLCC");
        }
    }
}

void call_show(void)
{
    if (!C.screen || C.state == CALL_NONE || s_in_screen || !s_screen || os_background() ||
        !os_current_app()) {
        return;
    }
    s_in_screen = true;
    if (s_screen()) {
        C.screen = false; /* put away: the Call key brings it back */
    }
    s_in_screen = false;
}

bool call_key(uint16_t code)
{
    if (code == KEY_VOL_UP || code == KEY_VOL_DOWN) {
        if (C.state == CALL_INCOMING) {
            call_silence();
            return true;
        }
        if (!call_busy()) {
            return false;
        }
        int v = call_volume() + (code == KEY_VOL_UP ? 1 : -1);
        v = v < 0 ? 0 : v > CALL_VOL_MAX ? CALL_VOL_MAX : v;
        cfg_set_int(VOLUME, v);
        char c[24];
        snprintf(c, sizeof(c), "AT+CLVL=%d", v);
        cell_at(c);
        if (s_in_screen) {
            evt_post_simple(EVT_NOTIFY); /* it shows there */
        } else {
            snprintf(c, sizeof(c), tr("Volume %d%%"), v * 100 / CALL_VOL_MAX);
            ui_toast(c, NULL, 0);
        }
        return true;
    }
    if (code != KEY_CALL || !call_can()) {
        return false;
    }
    if (C.state == CALL_INCOMING) {
        call_answer();
        return true;
    }
    if (call_busy()) {
        C.screen = true;
        call_show();
        return true;
    }
    char num[SMS_NUM_MAX] = "";
    if (s_here && s_here(num, sizeof(num))) {
        const char *no = num[0] ? call_dial(num) : NULL;
        if (no) {
            ui_toast(tr(no), NULL, 0);
        }
        call_show();
        return true;
    }
    return false;
}

void call_lid(bool closed)
{
    if (!closed) {
        call_answer();
    } else if (C.state == CALL_INCOMING) {
        call_silence(); /* opening it again still answers */
    } else {
        call_hangup();
    }
}
