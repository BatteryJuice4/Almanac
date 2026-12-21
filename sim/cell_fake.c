/*
 * cell_fake.c — a simulated SIMCom A7670 cellular modem (docs/cellular.md): the AT
 * commands os/cell.c uses, answered as the modem's AT manual describes, with a SIM
 * (optional PIN, blocked after three wrong ones), a network, a signal, SIM_SLOTS message
 * slots and a record of the texts sent. It starts RDY_MS after its power comes on and
 * says RDY. Texts go out after SEND_MS, as a network takes its time.
 *
 * Scripts (sim/README.md): `exp insert cellular`, `cell sms FROM TEXT...` (a text
 * arrives; long ones in parts), `cell sent TO TEXT...`, `cell sentcount N`, `cell stored
 * N`, `cell sim in|none`, `cell pin CODE|none`, `cell network home|roaming|searching|
 * denied`, `cell signal N` (AT+CSQ's 0..31, 99), `cell operator NAME...`, `cell fail N`
 * (the next N texts are refused), `cell silent on|off`, `cell is on|off`. In TEXT, \n is
 * a line break.
 *
 * Calls (docs/phone.md): `cell ring NUMBER|hidden` (somebody calls), `cell ringoff` (they give up),
 * `cell answer` (the one called answers), `cell busy`, `cell hangup` (the other side does), `cell
 * call none|dialing|alerting|incoming|active [NUMBER]` (fail unless), `cell tones DIGITS`, `cell
 * speaker|mute on|off`, `cell voicemail N` (N messages wait), `cell vmnumber NUMBER`.
 */
#include "cell_fake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/sms_pdu.h"
#include "sim.h"

#define SIM_SLOTS 20
#define RDY_MS    200
#define SEND_MS   300
#define OUT_MAX   8192
#define SENT_MAX  32
#define HELD_MAX  16

typedef struct {
    char to[SMS_NUM_MAX];
    uint16_t ref;
    uint8_t total, seq;
    char text[SMS_PART_UTF8];
} sent_t;

static bool s_in, s_power, s_running, s_echo = true, s_silent;
static uint64_t s_rdy_at; /* 0: not starting */
static bool s_sim = true, s_pin_ok = true;
static char s_pin[12];
static int s_pin_wrong;
static int s_net = 1; /* 0 searching, 1 home, 3 denied, 5 roaming */
static int s_csq = 20;
static char s_oper[32] = "Almanac Mobile";
static bool s_creg_urc, s_cereg_urc;
static bool s_volte = true, s_ireg_urc; /* the network's IMS (VoLTE); AT+CIREG=1 */
static char s_slot[SIM_SLOTS][SMS_PDU_HEX_MAX]; /* "" = empty */
static sent_t s_sent[SENT_MAX];
static int s_sent_n, s_fail;
static int s_mr;
/* Texts sent to the modem while it could not take them, delivered when it can */
static char s_held_from[HELD_MAX][SMS_NUM_MAX], s_held_text[HELD_MAX][SMS_TEXT_MAX * 3];
static int s_held_n;
/* From the PDA */
static char s_cmd[512];
static int s_cmd_n;
static int s_cmgs_len = -1; /* waiting for a PDU */
static char s_pdu_in[SMS_PDU_HEX_MAX];
static int s_pdu_n;
/* To the PDA: fed as it has room */
static char s_out[OUT_MAX];
static int s_out_n;
static char s_later[256]; /* the answer to a text being sent, at s_later_at */
static uint64_t s_later_at;

/* The call: the state as +CLCC gives it (0 active, 2 dialing, 3 alerting, 4 incoming, 5 waiting), -1: none */
typedef struct {
    int st;
    bool in;
    char num[SMS_NUM_MAX];
} fcall_t;
static fcall_t s_call[2] = {{.st = -1}, {.st = -1}}; /* its index is 1 more */
static uint64_t s_call_at; /* the next ring, or the next step of a call made */
static char s_tones[40], s_vmnum[SMS_NUM_MAX];
static bool s_spk, s_mic_off;

static void out(const char *s)
{
    int n = (int)strlen(s);
    if (s_out_n + n <= OUT_MAX) {
        memcpy(s_out + s_out_n, s, (size_t)n);
        s_out_n += n;
    }
}

static void line(const char *s) /* "\r\n<s>\r\n", as the modem frames its lines */
{
    out("\r\n");
    out(s);
    out("\r\n");
}

static void ok(void)
{
    line("OK");
}

static bool registered(void);

static void reg_urc(void)
{
    char b[32];
    if (s_creg_urc) {
        snprintf(b, sizeof(b), "+CREG: %d", s_net);
        line(b);
    }
    if (s_cereg_urc) {
        snprintf(b, sizeof(b), "+CEREG: %d", s_net);
        line(b);
    }
    if (s_ireg_urc) {
        snprintf(b, sizeof(b), "+CIREGU: %d", registered() && s_volte);
        line(b);
    }
}

static void clcc(int i, int st)
{
    char b[80];
    const fcall_t *c = &s_call[i];
    int n = snprintf(b, sizeof(b), "+CLCC: %d,%d,%d,0,0", i + 1, c->in, st);
    if (c->num[0]) {
        snprintf(b + n, sizeof(b) - (size_t)n, ",\"%s\",%d", c->num, c->num[0] == '+' ? 145 : 129);
    }
    line(b);
}

static void call_to(int i, int st)
{
    s_call[i].st = st;
    clcc(i, st);
    if (st == 0) {
        line("VOICE CALL: BEGIN");
    }
}

static void call_end(int i, const char *how)
{
    if (s_call[i].st < 0) {
        return;
    }
    bool talked = s_call[i].st == 0;
    s_call[i].st = -1;
    clcc(i, 6);
    line(talked ? "VOICE CALL: END: 000005" : how);
    s_spk = s_mic_off = false;
    if (i == 0 && s_call[1].st >= 0) { /* the one waiting rings now */
        call_to(1, 4);
        s_call_at = hal_time_ms();
    }
}

static bool registered(void)
{
    return s_running && s_sim && s_pin_ok && (s_net == 1 || s_net == 5);
}

static int used(void)
{
    int n = 0;
    for (int i = 0; i < SIM_SLOTS; i++) {
        n += s_slot[i][0] != '\0';
    }
    return n;
}

/* A text from the network into the SIM's slots: +CMTI for each part, RI pulled. */
static bool deliver(const char *from, const char *text)
{
    int parts = sms_parts(text, NULL, NULL);
    if (parts == 0) {
        return false;
    }
    static uint8_t ref = 7;
    ref++;
    for (int p = 1; p <= parts; p++) {
        int slot = 0;
        while (slot < SIM_SLOTS && s_slot[slot][0]) {
            slot++;
        }
        if (slot == SIM_SLOTS) {
            LOG_W("cellfake", "SIM full: a text is lost");
            return false;
        }
        sms_encode_deliver(from, hal_rtc_get(), text, p, ref, s_slot[slot], SMS_PDU_HEX_MAX);
        char b[32];
        snprintf(b, sizeof(b), "+CMTI: \"SM\",%d", slot);
        line(b);
    }
    sim_link_int(PDA_FEAT_CELLULAR); /* RI: wakes the PDA */
    return true;
}

static void deliver_held(void)
{
    while (s_held_n > 0 && registered()) {
        deliver(s_held_from[0], s_held_text[0]);
        s_held_n--;
        memmove(s_held_from, s_held_from + 1, sizeof(s_held_from[0]) * (size_t)s_held_n);
        memmove(s_held_text, s_held_text + 1, sizeof(s_held_text[0]) * (size_t)s_held_n);
    }
}

void sim_cell_plugged(bool on)
{
    s_in = on;
    s_power = s_running = false;
    s_rdy_at = 0;
    s_silent = false;
    s_sim = true;
    s_pin[0] = '\0';
    s_pin_ok = true;
    s_pin_wrong = 0;
    s_net = 1;
    s_csq = 20;
    snprintf(s_oper, sizeof(s_oper), "Almanac Mobile");
    memset(s_slot, 0, sizeof(s_slot));
    s_sent_n = s_fail = s_held_n = 0;
    s_call[0].st = s_call[1].st = -1;
    s_tones[0] = s_vmnum[0] = '\0';
    s_spk = s_mic_off = false;
    s_out_n = 0;
    s_later_at = 0;
}

void sim_cell_power(bool on)
{
    on = on && s_in;
    if (on && !s_power) { /* the modem starts */
        s_rdy_at = hal_time_ms() + RDY_MS;
        s_running = false;
        s_echo = true;
        s_creg_urc = s_cereg_urc = s_ireg_urc = false;
        s_pin_ok = s_pin[0] == '\0';
        s_cmd_n = 0;
        s_cmgs_len = -1;
        s_out_n = 0;
        s_later_at = 0;
    } else if (!on && s_power) {
        s_call[0].st = s_call[1].st = -1;
        s_running = false;
        s_rdy_at = 0;
        s_out_n = 0;
        s_later_at = 0;
    }
    s_power = on;
}

bool sim_cell_on(void)
{
    return s_in;
}

static void cmgr(int slot)
{
    if (slot < 0 || slot >= SIM_SLOTS) {
        line("+CMS ERROR: 321"); /* invalid index */
        return;
    }
    if (s_slot[slot][0]) {
        char b[48];
        snprintf(b, sizeof(b), "+CMGR: 0,,%d", (int)strlen(s_slot[slot]) / 2 - 1);
        line(b);
        out(s_slot[slot]);
        out("\r\n");
    }
    ok();
}

static void command(const char *c)
{
    if (s_echo) {
        out(c);
        out("\r");
    }
    if (!strcmp(c, "AT") || !strncmp(c, "AT+CMEE", 7) || !strncmp(c, "AT+CMGF", 7) ||
        !strncmp(c, "AT+CNMI", 7) || !strncmp(c, "AT+COPS=", 8)) {
        ok();
    } else if (!strcmp(c, "ATE0")) {
        s_echo = false;
        ok();
    } else if (!strcmp(c, "AT+CPIN?")) {
        if (!s_sim) {
            line("+CME ERROR: 10");
        } else {
            line(s_pin_wrong >= 3 ? "+CPIN: SIM PUK"
                 : s_pin_ok       ? "+CPIN: READY"
                                  : "+CPIN: SIM PIN");
            ok();
        }
    } else if (!strncmp(c, "AT+CPIN=", 8)) {
        char code[16] = "";
        sscanf(c + 8, "\"%15[0-9]\"", code);
        if (!s_sim || s_pin_wrong >= 3) {
            line("+CME ERROR: 10");
        } else if (s_pin_ok) {
            line("+CME ERROR: 3"); /* not allowed: no PIN asked for */
        } else if (!strcmp(code, s_pin)) {
            s_pin_ok = true;
            s_pin_wrong = 0;
            ok();
            line("+CPIN: READY");
            reg_urc();
            deliver_held();
        } else {
            s_pin_wrong++;
            line("+CME ERROR: 16"); /* incorrect password */
        }
    } else if (!strncmp(c, "AT+CPMS=", 8)) {
        char b[48];
        snprintf(b, sizeof(b), "+CPMS: %d,%d,%d,%d,%d,%d", used(), SIM_SLOTS, used(), SIM_SLOTS,
                 used(), SIM_SLOTS);
        line(b);
        ok();
    } else if (!strcmp(c, "AT+CPMS?")) {
        char b[80];
        snprintf(b, sizeof(b), "+CPMS: \"SM\",%d,%d,\"SM\",%d,%d,\"SM\",%d,%d", used(), SIM_SLOTS,
                 used(), SIM_SLOTS, used(), SIM_SLOTS);
        line(b);
        ok();
    } else if (!strncmp(c, "AT+CREG=", 8) || !strncmp(c, "AT+CEREG=", 9)) {
        bool e = c[4] == 'E'; /* AT+CEREG */
        bool on = atoi(c + (e ? 9 : 8)) != 0;
        if (e) {
            s_cereg_urc = on;
        } else {
            s_creg_urc = on;
        }
        ok();
    } else if (!strcmp(c, "AT+CREG?") || !strcmp(c, "AT+CEREG?")) {
        bool e = c[4] == 'E'; /* AT+CEREG */
        char b[32];
        snprintf(b, sizeof(b), "%s %d,%d", e ? "+CEREG:" : "+CREG:", e ? s_cereg_urc : s_creg_urc,
                 s_sim && s_pin_ok ? s_net : 0);
        line(b);
        ok();
    } else if (!strcmp(c, "AT+COPS?")) {
        char b[64];
        if (registered()) {
            snprintf(b, sizeof(b), "+COPS: 0,0,\"%s\",7", s_oper);
        } else {
            snprintf(b, sizeof(b), "+COPS: 0");
        }
        line(b);
        ok();
    } else if (!strcmp(c, "AT+CSQ")) {
        char b[32];
        snprintf(b, sizeof(b), "+CSQ: %d,99", registered() || s_net == 0 ? s_csq : 99);
        line(b);
        ok();
    } else if (!strncmp(c, "AT+CMGR=", 8)) {
        cmgr(atoi(c + 8));
    } else if (!strncmp(c, "AT+CMGD=", 8)) {
        int slot = atoi(c + 8);
        if (slot >= 0 && slot < SIM_SLOTS) {
            s_slot[slot][0] = '\0';
            ok();
        } else {
            line("+CMS ERROR: 321");
        }
    } else if (!strncmp(c, "AT+CMGS=", 8)) {
        if (!registered()) {
            line("+CMS ERROR: 331"); /* no network service */
        } else {
            s_cmgs_len = atoi(c + 8);
            s_pdu_n = 0;
            out("\r\n> ");
        }
    } else if (!strcmp(c, "AT+CLCC=1") || !strncmp(c, "AT+CLVL=", 8)) {
        ok();
    } else if (!strcmp(c, "AT+CLCC")) {
        for (int i = 0; i < 2; i++) {
            if (s_call[i].st >= 0) {
                clcc(i, s_call[i].st);
            }
        }
        ok();
    } else if (!strncmp(c, "ATD", 3) && strchr(c, ';')) {
        char num[SMS_NUM_MAX];
        snprintf(num, sizeof(num), "%.*s", (int)strcspn(c + 3, ";"), c + 3);
        bool sos = !strcmp(num, "112") || !strcmp(num, "911");
        if (s_call[0].st >= 0 || !(registered() || sos)) {
            line("+CME ERROR: 30"); /* no network service */
            return;
        }
        snprintf(s_call[0].num, sizeof(s_call[0].num), "%s", num);
        s_call[0].in = false;
        s_tones[0] = '\0';
        ok();
        call_to(0, 2);
        s_call_at = hal_time_ms() + SEND_MS;
    } else if (!strcmp(c, "ATA")) {
        int i = s_call[0].st == 4 ? 0 : s_call[1].st == 4 ? 1 : -1;
        if (i < 0) {
            line("NO CARRIER");
            return;
        }
        ok();
        call_to(i, 0);
        s_tones[0] = '\0';
    } else if (!strcmp(c, "AT+CHUP")) {
        ok();
        call_end(s_call[0].st >= 0 ? 0 : 1, "NO CARRIER");
    } else if (!strncmp(c, "AT+VTS=", 7)) {
        size_t n = strlen(s_tones);
        if (n + 1 < sizeof(s_tones)) {
            s_tones[n] = c[8];
            s_tones[n + 1] = '\0';
        }
        ok();
    } else if (!strncmp(c, "AT+CSDVC=", 9)) {
        s_spk = c[9] == '3';
        ok();
    } else if (!strncmp(c, "AT+CMUT=", 8)) {
        s_mic_off = c[8] == '1';
        ok();
    } else if (!strncmp(c, "AT+CIREG=", 9)) {
        s_ireg_urc = c[9] == '1';
        ok();
    } else if (!strcmp(c, "AT+CIREG?")) {
        char b[32];
        snprintf(b, sizeof(b), "+CIREG: %d,%d", s_ireg_urc, registered() && s_volte);
        line(b);
        ok();
    } else if (!strcmp(c, "AT+CSVM?")) {
        char b[48];
        snprintf(b, sizeof(b), "+CSVM: %d,\"%s\",129", s_vmnum[0] != '\0', s_vmnum);
        line(b);
        ok();
    } else if (!strcmp(c, "AT+CPOF")) {
        ok();
        s_running = false; /* it says nothing more until its power is cut and comes back */
    } else {
        line("ERROR");
    }
}

/* The PDU after the prompt, ended by Ctrl-Z. */
static void pdu_done(void)
{
    s_pdu_in[s_pdu_n] = '\0';
    s_cmgs_len = -1;
    sms_deliver_t d;
    char b[48];
    if ((int)strlen(s_pdu_in) / 2 - 1 > 175 || !sms_decode_submit(s_pdu_in, &d)) {
        snprintf(s_later, sizeof(s_later), "\r\n+CMS ERROR: 304\r\n"); /* invalid PDU */
    } else if (s_fail > 0) {
        s_fail--;
        snprintf(s_later, sizeof(s_later), "\r\n+CMS ERROR: 500\r\n"); /* unknown error */
    } else {
        if (s_sent_n == SENT_MAX) {
            memmove(s_sent, s_sent + 1, sizeof(s_sent[0]) * (SENT_MAX - 1));
            s_sent_n--;
        }
        sent_t *t = &s_sent[s_sent_n++];
        snprintf(t->to, sizeof(t->to), "%s", d.from);
        t->ref = d.ref;
        t->total = d.total;
        t->seq = d.seq;
        snprintf(t->text, sizeof(t->text), "%s", d.text);
        snprintf(b, sizeof(b), "+CMGS: %d", ++s_mr & 0xFF);
        snprintf(s_later, sizeof(s_later), "\r\n%s\r\n\r\nOK\r\n", b);
    }
    s_later_at = hal_time_ms() + SEND_MS;
}

void sim_cell_from_pda(const uint8_t *data, int len)
{
    if (!s_power || !s_running || s_silent) {
        return;
    }
    for (int i = 0; i < len; i++) {
        char c = (char)data[i];
        if (s_cmgs_len >= 0) {
            if (c == 0x1A) {
                pdu_done();
            } else if (c == 0x1B) { /* Esc: given up */
                s_cmgs_len = -1;
                ok();
            } else if (s_pdu_n < SMS_PDU_HEX_MAX - 1 && c != '\r' && c != '\n') {
                s_pdu_in[s_pdu_n++] = c;
            }
            continue;
        }
        if (c == '\r' || c == '\n') {
            if (s_cmd_n > 0) {
                s_cmd[s_cmd_n] = '\0';
                s_cmd_n = 0;
                command(s_cmd);
            }
        } else if (s_cmd_n < (int)sizeof(s_cmd) - 1) {
            s_cmd[s_cmd_n++] = c;
        }
    }
}

int32_t sim_cell_due_ms(void)
{
    if (!s_power) {
        return -1;
    }
    uint64_t now = hal_time_ms(), due = UINT64_MAX;
    if (s_out_n > 0 && sim_link_feed(PDA_FEAT_CELLULAR, NULL, 0) == 0) {
        due = now + 1; /* the rest when the PDA has read some */
    }
    if (s_rdy_at && s_rdy_at < due) {
        due = s_rdy_at;
    }
    if (s_later_at && s_later_at < due) {
        due = s_later_at;
    }
    for (int i = 0; i < 2; i++) { /* rings again, or the far end starts to ring */
        if (s_running && (s_call[i].st == 4 || s_call[i].st == 2) && s_call_at < due) {
            due = s_call_at;
        }
    }
    if (due == UINT64_MAX) {
        return -1;
    }
    return due <= now ? 0 : (int32_t)(due - now);
}

void sim_cell_tick(void)
{
    if (!s_power) {
        return;
    }
    uint64_t now = hal_time_ms();
    if (s_rdy_at && now >= s_rdy_at) {
        s_rdy_at = 0;
        s_running = true;
        line("RDY");
        if (s_pin_ok && s_sim) {
            line("+CPIN: READY");
        }
        line("SMS DONE");
        deliver_held();
    }
    if (s_later_at && now >= s_later_at) {
        s_later_at = 0;
        if (s_running) {
            out(s_later);
        }
    }
    if (s_running && now >= s_call_at) {
        if (s_call[0].st == 2) {
            call_to(0, 3);
        } else if (s_call[0].st == 4 || s_call[1].st == 4) {
            line("RING");
            s_call_at = now + 5000;
            sim_link_int(PDA_FEAT_CELLULAR); /* RI */
        }
    }
    if (s_out_n > 0) {
        int n = sim_link_feed(PDA_FEAT_CELLULAR, (const uint8_t *)s_out, s_out_n);
        if (n > 0) {
            memmove(s_out, s_out + n, (size_t)(s_out_n - n));
            s_out_n -= n;
        } else if (n < 0) {
            s_out_n = 0; /* nobody listening */
        }
    }
}

/* ---- Scripts ---- */

static void join(char **argv, int argc, char *out_s, int cap)
{
    int n = 0;
    out_s[0] = '\0';
    for (int i = 0; i < argc; i++) {
        for (const char *p = argv[i]; *p && n < cap - 2; p++) {
            if (p[0] == '\\' && p[1] == 'n') {
                out_s[n++] = '\n';
                p++;
            } else {
                out_s[n++] = *p;
            }
        }
        if (i + 1 < argc && n < cap - 2) {
            out_s[n++] = ' ';
        }
    }
    out_s[n] = '\0';
}

/* The last whole text sent to `to`, its parts joined; false if none. */
static bool last_sent(const char *to, char *text, int cap)
{
    for (int i = s_sent_n - 1; i >= 0; i--) {
        if (!sms_number_same(s_sent[i].to, to) || s_sent[i].seq != s_sent[i].total) {
            continue;
        }
        int first = i - (s_sent[i].total - 1);
        if (first < 0) {
            return false;
        }
        text[0] = '\0';
        for (int k = first; k <= i; k++) {
            strncat(text, s_sent[k].text, (size_t)(cap - 1) - strlen(text));
        }
        return true;
    }
    return false;
}

static int whole_sent(void)
{
    int n = 0;
    for (int i = 0; i < s_sent_n; i++) {
        n += s_sent[i].seq == s_sent[i].total;
    }
    return n;
}

bool sim_cell_command(int argc, char **argv, const char **why)
{
    static char msg[160];
    static char text[SMS_TEXT_MAX * 3];
    *why = msg;
    const char *c = argv[0];
    if (!strcmp(c, "sms") && argc >= 3) {
        join(argv + 2, argc - 2, text, sizeof(text));
        if (registered()) {
            if (!deliver(argv[1], text)) {
                snprintf(msg, sizeof(msg), "cell sms: could not deliver");
                return false;
            }
        } else if (s_held_n < HELD_MAX) { /* the network keeps it until the modem is on */
            snprintf(s_held_from[s_held_n], sizeof(s_held_from[0]), "%s", argv[1]);
            snprintf(s_held_text[s_held_n], sizeof(s_held_text[0]), "%s", text);
            s_held_n++;
        }
        return true;
    }
    if (!strcmp(c, "sent") && argc >= 3) {
        join(argv + 2, argc - 2, text, sizeof(text));
        static char got[SMS_TEXT_MAX * 3];
        if (!last_sent(argv[1], got, sizeof(got))) {
            snprintf(msg, sizeof(msg), "cell sent: nothing sent to %s", argv[1]);
            return false;
        }
        if (strcmp(got, text)) {
            snprintf(msg, sizeof(msg), "cell sent: to %s went \"%.60s\"", argv[1], got);
            return false;
        }
        return true;
    }
    if (!strcmp(c, "sentcount") && argc == 2) {
        if (whole_sent() != atoi(argv[1])) {
            snprintf(msg, sizeof(msg), "cell sentcount: %d texts sent", whole_sent());
            return false;
        }
        return true;
    }
    if (!strcmp(c, "stored") && argc == 2) {
        if (used() != atoi(argv[1])) {
            snprintf(msg, sizeof(msg), "cell stored: %d on the SIM", used());
            return false;
        }
        return true;
    }
    if (!strcmp(c, "ring") && argc == 2) {
        int i = s_call[0].st >= 0 ? 1 : 0;
        if (!registered() || s_call[i].st >= 0) {
            snprintf(msg, sizeof(msg), "cell ring: the phone can't be reached");
            return false;
        }
        snprintf(s_call[i].num, sizeof(s_call[i].num), "%s", strcmp(argv[1], "hidden") ? argv[1] : "");
        s_call[i].in = true;
        call_to(i, i ? 5 : 4);
        s_call_at = i ? s_call_at : hal_time_ms();
        sim_link_int(PDA_FEAT_CELLULAR);
        return true;
    }
    if (!strcmp(c, "ringoff") || !strcmp(c, "hangup") || !strcmp(c, "busy")) {
        int i = !strcmp(c, "ringoff") && s_call[1].st >= 0 ? 1 : 0;
        if (s_call[i].st < 0) {
            snprintf(msg, sizeof(msg), "cell %s: there is no call", c);
            return false;
        }
        call_end(i, !strcmp(c, "busy") ? "BUSY" : "NO CARRIER");
        return true;
    }
    if (!strcmp(c, "answer")) {
        if (s_call[0].st != 2 && s_call[0].st != 3) {
            snprintf(msg, sizeof(msg), "cell answer: nobody is being called");
            return false;
        }
        call_to(0, 0);
        return true;
    }
    if (!strcmp(c, "call") && argc >= 2) {
        static const char *const k[] = {"none", "active", "held", "dialing", "alerting", "incoming"};
        int st = s_call[0].st >= 0 ? s_call[0].st : s_call[1].st;
        const char *num = s_call[0].st >= 0 ? s_call[0].num : s_call[1].num;
        if (strcmp(k[st + 1 < 6 ? st + 1 : 5], argv[1]) || (argc > 2 && strcmp(num, argv[2]))) {
            snprintf(msg, sizeof(msg), "cell call: it is %s %s", k[st + 1 < 6 ? st + 1 : 5], st < 0 ? "" : num);
            return false;
        }
        return true;
    }
    if (!strcmp(c, "tones") && argc == 2) {
        snprintf(msg, sizeof(msg), "cell tones: %s", s_tones);
        return !strcmp(s_tones, argv[1]);
    }
    if ((!strcmp(c, "speaker") || !strcmp(c, "mute")) && argc == 2) {
        bool on = c[0] == 's' ? s_spk : s_mic_off;
        snprintf(msg, sizeof(msg), "cell %s: it is %s", c, on ? "on" : "off");
        return on == !strcmp(argv[1], "on");
    }
    if (!strcmp(c, "vmnumber") && argc == 2) {
        snprintf(s_vmnum, sizeof(s_vmnum), "%s", argv[1]);
        return true;
    }
    if (!strcmp(c, "voicemail") && argc == 2) { /* the network's message waiting news */
        int slot = 0;
        while (slot < SIM_SLOTS && s_slot[slot][0]) {
            slot++;
        }
        if (slot == SIM_SLOTS || !registered()) {
            snprintf(msg, sizeof(msg), "cell voicemail: could not deliver");
            return false;
        }
        /* a text of one space, made into the news: its coding C0/C8 (TS 23.038) and a header that
         * says how many wait (TS 23.040 9.2.3.24.2) */
        int len = sms_encode_deliver("+15550000", hal_rtc_get(), " ", 1, 0, s_slot[slot], SMS_PDU_HEX_MAX);
        char *h = s_slot[slot];
        int count = atoi(argv[1]);
        h[2] = '4'; /* there is a header */
        memcpy(h + len - 4 - 14 - 2, count ? "C8" : "C0", 2);
        snprintf(h + len - 4, SMS_PDU_HEX_MAX - (size_t)len, "0604010200%02X00", count & 0xFF);
        char b[32];
        snprintf(b, sizeof(b), "+CMTI: \"SM\",%d", slot);
        line(b);
        sim_link_int(PDA_FEAT_CELLULAR);
        return true;
    }
    if (!strcmp(c, "sim") && argc == 2) {
        s_sim = !strcmp(argv[1], "in");
        return true;
    }
    if (!strcmp(c, "pin") && argc == 2) {
        snprintf(s_pin, sizeof(s_pin), "%s", strcmp(argv[1], "none") ? argv[1] : "");
        s_pin_wrong = 0;
        return true;
    }
    if (!strcmp(c, "volte") && argc == 2 && (!strcmp(argv[1], "on") || !strcmp(argv[1], "off"))) {
        s_volte = !strcmp(argv[1], "on");
        if (s_running && s_ireg_urc && registered()) {
            line(s_volte ? "+CIREGU: 1" : "+CIREGU: 0");
        }
        return true;
    }
    if (!strcmp(c, "network") && argc == 2) {
        static const char *const names[] = {"searching", "home", "", "denied", "", "roaming"};
        for (int i = 0; i < 6; i++) {
            if (names[i][0] && !strcmp(argv[1], names[i])) {
                s_net = i;
                if (s_running && s_sim && s_pin_ok) {
                    reg_urc();
                    deliver_held();
                }
                return true;
            }
        }
        snprintf(msg, sizeof(msg), "cell network: home|roaming|searching|denied");
        return false;
    }
    if (!strcmp(c, "signal") && argc == 2) {
        s_csq = atoi(argv[1]);
        return true;
    }
    if (!strcmp(c, "operator") && argc >= 2) {
        join(argv + 1, argc - 1, s_oper, sizeof(s_oper));
        return true;
    }
    if (!strcmp(c, "fail") && argc == 2) {
        s_fail = atoi(argv[1]);
        return true;
    }
    if (!strcmp(c, "silent") && argc == 2) {
        s_silent = !strcmp(argv[1], "on");
        return true;
    }
    if (!strcmp(c, "is") && argc == 2) {
        bool want = !strcmp(argv[1], "on");
        bool on = s_power && (s_running || s_rdy_at);
        if (on != want) {
            snprintf(msg, sizeof(msg), "cell is: the modem is %s", on ? "on" : "off");
            return false;
        }
        return true;
    }
    snprintf(msg, sizeof(msg), "cell: unknown command '%s'", c);
    return false;
}
