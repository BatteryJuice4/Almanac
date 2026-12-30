/*
 * cell.c — the cellular modem's service (cell.h, docs/cellular.md).
 *
 * One AT command at a time. The modem's answers come as lines: information lines
 * (+CMGR: ..., the PDU after it), then OK, ERROR, +CME ERROR: n or +CMS ERROR: n. Lines
 * nobody asked for (+CMTI, +CREG, +CEREG, RDY, ...) can come at any time. Sending a text
 * is AT+CMGS=<length>, the modem's "> " prompt, then the PDU and Ctrl-Z.
 *
 * Work, in this order, whenever no command is waiting: the set-up list, reading texts the
 * modem told us about (+CMTI, or AT+CMGL at start), deleting the ones saved, the text to
 * send, the signal and network when asked for.
 *
 * Long texts come in parts, each its own message on the SIM. A part is noted (its SIM
 * slot) and left there until all its parts have come; then they are read again in order,
 * joined, saved as one text and deleted. A part whose others never come stays on the SIM
 * (and is read again at each start); it never blocks other texts.
 */
#include "os/announce.h"
#include "os/cell.h"
#include "os/tr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/call.h"
#include "os/cfg.h"
#include "os/part.h"
#include "os/dbindex.h"
#include "os/fs.h"
#include "os/json.h"
#include "os/lock.h"
#include "os/notify.h"
#include "os/sounds.h"
#include "pda.h"
#include "ui/form.h"

#define TAG "cell"

#define LINE_MAX   (SMS_PDU_HEX_MAX + 32)
#define CMD_MS     5000  /* an answer to an ordinary command */
#define SEND_MS    60000 /* a text going out: the network can take its time */
#define BOOT_MS    1000  /* "AT" again while the modem starts */
#define BOOT_TRIES 25
#define OFF_MS     3000 /* AT+CPOF: then the power goes anyway */
#define READS_MAX  24
#define PENDS_MAX  3
#define JOIN_MAX   2048
#define CALL_MS    10000 /* an answer to a call's command */
#define ATS_MAX    8

typedef enum {
    K_NONE,
    K_BOOT,  /* "AT" until it answers */
    K_SETUP, /* one of SETUP[] */
    K_PIN,   /* AT+CPIN="..." */
    K_CPIN,  /* AT+CPIN? after the PIN */
    K_CSQ,
    K_COPS,
    K_CMGR, /* reading one */
    K_CMGD, /* deleting one */
    K_CMGS, /* waiting for the prompt */
    K_BODY, /* the PDU sent: waiting for +CMGS and OK */
    K_CPOF, /* turning the modem off */
    K_CALL, /* one of the call's (os/call.c) */
} kind_t;

static const char *const SETUP[] = {
    "ATE0",                         /* no echo */
    "AT+CMEE=1",                    /* numbered errors */
    "AT+CLCC=1",                    /* calls report themselves; before the SIM: emergencies */
    "AT+CPIN?",                     /* the SIM: ready, PIN, PUK, none */
    "AT+CMGF=0",                    /* PDU mode */
    "AT+CPMS=\"SM\",\"SM\",\"SM\"", /* texts on the SIM */
    "AT+CNMI=2,1,0,0,0",            /* a new text: +CMTI with its slot (and RI pulses) */
    "AT+CREG=1",                    /* registration changes as +CREG / +CEREG */
    "AT+CEREG=1",
    "AT+CIREG=1", /* IMS (VoLTE) registration changes as +CIREGU (3GPP TS 27.007 8.71) */
    "AT+COPS=3,0", /* the operator by its long name */
    "AT+CREG?",
    "AT+CEREG?",
    "AT+CIREG?",
    "AT+COPS?",
    "AT+CSQ",
    "AT+CPMS?", /* texts already waiting: how many, how many slots */
    "AT+CSVM?", /* the voicemail's number */
    "AT+CLCC",  /* a call already ringing: it woke the device */
};
#define SETUP_N   (int)(sizeof(SETUP) / sizeof(SETUP[0]))
#define SETUP_PIN 3

typedef struct {
    bool used;
    char from[SMS_NUM_MAX];
    uint16_t ref;
    uint8_t total;
    int64_t time;
    int16_t slot[SMS_PARTS_MAX]; /* SIM slot of each part, -1 not yet */
} pend_t;

/* The big buffers, in the service's PSRAM area (hal_cell_area()). */
typedef struct {
    char line[LINE_MAX];
    char pdu[SMS_PDU_HEX_MAX];        /* the PDU of the text being read */
    char join_text[JOIN_MAX];         /* a long text being joined */
    char out_text[CELL_TEXT_MAX + 1]; /* the text being sent */
    char out_pdu[SMS_PDU_HEX_MAX];    /* its part being sent */
    char long_text[CELL_LONG_MAX + 1]; /* a message going as numbered texts (cell_send_long) */
} area_t;
_Static_assert(sizeof(area_t) <= HAL_CELL_AREA_BYTES, "the cellular buffers fit their area");
static area_t *A; /* NULL if the board's PSRAM failed: then the module is not used */

static const os_app_t *s_app;
static cell_state_t s_state = CELL_NONE;
static kind_t s_kind;
static uint64_t s_sent_at;
static uint32_t s_timeout;
static int s_setup, s_boot_tries, s_retries;
static bool s_setup_done;
static int s_line_n;
static char s_oper[CELL_OPER_MAX];
static int s_bars = -1;
static int s_creg, s_cereg; /* registration: 0 none, 1 home, 2 searching, 3 denied, 5 roaming */
static int s_ims = -1;      /* IMS (VoLTE) registration: -1 not known, 0 no, 1 yes */
static bool s_watch, s_want_csq, s_want_reg;
static uint64_t s_watch_at;
static int s_unread;
static bool s_off_pending; /* turning off: AT+CPOF, then the power */
static bool s_need_start;  /* Cellular turned on: set it up once it is powered */

/* Reading */
static int16_t s_reads[READS_MAX], s_dels[READS_MAX];
static int s_read_n, s_del_n;
static int s_cur_slot = -1; /* the slot being read */
static bool s_cur_scan;     /* ... while looking through the slots at start */
static int s_scan_next, s_scan_total, s_scan_left; /* slots to look in, texts not found yet */
static bool s_got_cmgr;                            /* +CMGR came: the next line is its PDU */
static pend_t s_pend[PENDS_MAX];
static int s_join = -1, s_join_seq; /* the long text being joined, the part read next */
static int s_join_len;

/* Sending */
static char s_out_to[SMS_NUM_MAX];
static int s_out_part, s_out_parts; /* 0: nothing to send */
static int s_long_i, s_long_n;      /* the numbered text being sent, of how many; 0: none */
static uint8_t s_out_ref;
static int s_out_len;

/* The call's commands, in order */
static char s_at[ATS_MAX][40];
static int s_at_n;
static char s_at_now[40]; /* the one sent */

static void post(uint16_t id, int value)
{
    evt_t e = {.type = EVT_EXP};
    e.ctl.id = id;
    e.ctl.value = (int16_t)value;
    evt_post(&e);
}

static void set_state(cell_state_t st)
{
    if (st != s_state) {
        s_state = st;
        if (st == CELL_OFF || st == CELL_FAILED) {
            call_modem_gone();
        }
        post(CELL_EV_STATUS, st);
    }
}

static int s_from; /* the modem in use: built in or a module (PDA_HERE_*) */

void cell_set_app(const os_app_t *app)
{
    s_app = app;
}

bool cell_present(void)
{
    return part_src(PDA_FEAT_CELLULAR) != PDA_HERE_NO;
}

bool cell_on(void)
{
    return cfg_get_bool("cell.on", hal_keypad() == HAL_KEYPAD_PHONE) /* a phone's: on */;
}

bool cell_alerts(void)
{
    return cfg_get_bool("cell.alert", true);
}

void cell_set_alerts(bool on)
{
    cfg_set_bool("cell.alert", on);
}

cell_state_t cell_state(void)
{
    if (!cell_present()) {
        return CELL_NONE;
    }
    if (!A) {
        return CELL_FAILED;
    }
    return cell_on() ? s_state : CELL_OFF;
}

const char *cell_operator(void)
{
    return cell_state() == CELL_READY ? s_oper : "";
}

int cell_bars(void)
{
    cell_state_t st = cell_state();
    return st == CELL_READY || st == CELL_SEARCHING ? s_bars : -1;
}

bool cell_roaming(void)
{
    return cell_state() == CELL_READY && (s_creg == 5 || s_cereg == 5);
}

const char *cell_state_text(void)
{
    switch (cell_state()) {
    case CELL_NONE:
        return "No cellular module";
    case CELL_OFF:
        return "Cellular is off";
    case CELL_STARTING:
        return "Starting modem...";
    case CELL_NO_SIM:
        return "No SIM card";
    case CELL_PIN:
        return "SIM PIN required";
    case CELL_PUK:
        return "SIM card blocked";
    case CELL_SEARCHING:
        return "Searching for network...";
    case CELL_DENIED:
        return "SIM rejected by network";
    case CELL_READY:
        return s_oper[0] ? s_oper : "Connected";
    case CELL_FAILED:
    default:
        return "Modem not responding";
    }
}

int cell_bars_of_csq(int rssi)
{
    if (rssi < 0 || rssi > 31) {
        return -1; /* 99: not known */
    }
    return rssi < 2 ? 0 : rssi < 10 ? 1 : rssi < 15 ? 2 : rssi < 20 ? 3 : 4;
}

int cell_unread(void)
{
    return s_unread;
}

void cell_clear_unread(void)
{
    s_unread = 0;
}

int cell_volte(void)
{
    return cell_state() == CELL_READY ? s_ims : -1;
}

bool cell_sending(void)
{
    return s_out_parts > 0;
}

const char *cell_sending_to(void)
{
    return s_out_parts > 0 ? s_out_to : "";
}

/* ---- Commands ---- */

static void send_line(kind_t k, const char *cmd, uint32_t timeout)
{
    char buf[64];
    int n = snprintf(buf, sizeof(buf), "%s\r", cmd);
    s_kind = k;
    s_sent_at = hal_time_ms();
    s_timeout = timeout;
    s_got_cmgr = false;
    if (k != K_SETUP && k != K_CPIN) {
        s_retries = 0;
    }
    part_uart_write(PDA_FEAT_CELLULAR, (const uint8_t *)buf, n);
}

static void reset(void)
{
    s_at_n = 0;
    s_at_now[0] = '\0';
    call_modem_gone();
    s_kind = K_NONE;
    s_setup = 0;
    s_setup_done = false;
    s_boot_tries = 0;
    s_line_n = 0;
    s_oper[0] = '\0';
    s_bars = -1;
    s_creg = s_cereg = 0;
    s_ims = -1;
    s_read_n = s_del_n = 0;
    s_cur_slot = -1;
    s_scan_next = s_scan_total = s_scan_left = 0;
    s_join = -1;
    memset(s_pend, 0, sizeof(s_pend));
}

static void fail_send(void);
static bool start_piece(int i);

/* The modem is powered (EXP_EV_READY) or Cellular was turned on: set it up. */
static void start(void)
{
    reset();
    set_state(CELL_STARTING);
    s_boot_tries = 1;
    send_line(K_BOOT, "AT", BOOT_MS);
}

static void update_reg(void)
{
    if (s_state < CELL_SEARCHING || s_state == CELL_FAILED) {
        return; /* not that far yet */
    }
    int r = s_creg == 1 || s_creg == 5 ? s_creg : s_cereg;
    if (r == 1 || r == 5) {
        set_state(CELL_READY);
    } else if (s_creg == 3 || s_cereg == 3) {
        set_state(CELL_DENIED);
    } else {
        set_state(CELL_SEARCHING);
    }
}

/* ---- Saving ---- */

/* Writes s to fd as a JSON string, through a small buffer. */
static void write_json_str(int fd, const char *s)
{
    char b[96];
    int n = 0;
    b[n++] = '"';
    for (; *s; s++) {
        if (n > (int)sizeof(b) - 8) {
            hal_fs_write(fd, b, n);
            n = 0;
        }
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            b[n++] = '\\';
            b[n++] = (char)c;
        } else if (c == '\n') {
            b[n++] = '\\';
            b[n++] = 'n';
        } else if (c < 0x20) {
            n += snprintf(b + n, sizeof(b) - (size_t)n, "\\u%04x", c);
        } else {
            b[n++] = (char)c;
        }
    }
    b[n++] = '"';
    hal_fs_write(fd, b, n);
}

/* One JSON line in CELL_LOG (docs/cellular.md). */
static void log_text(const char *num, int64_t time, const char *text, bool out, bool failed)
{
    fs_mkdirs(CELL_DIR);
    dbx_stamp_t before;
    bool had = dbx_stamp(CELL_LOG, &before) == 0;
    int fd = hal_fs_open(CELL_LOG, HAL_FS_WRITE | HAL_FS_APPEND);
    if (fd < 0) {
        LOG_W(TAG, "log: %d", fd);
        return;
    }
    char b[96];
    hal_fs_write(fd, "{\"num\":", 7);
    write_json_str(fd, num);
    int n = snprintf(b, sizeof(b), ",\"time\":%lld,%s\"text\":", (long long)time,
                     !out     ? "\"unread\":true,"
                     : failed ? "\"out\":true,\"failed\":true,"
                              : "\"out\":true,");
    hal_fs_write(fd, b, n);
    write_json_str(fd, text);
    hal_fs_write(fd, "}\n", 2);
    hal_fs_close(fd);
    if (had) {
        dbx_appended(CELL_LOG_IDX, CELL_LOG_TAG, &before, CELL_LOG);
    }
}

/* An alert waiting until the bytes in hand are dealt with (an alert's own event loop
 * reads the UART again). */
static char s_alert_from[SMS_NUM_MAX], s_alert_text[160];
static bool s_alert_pending, s_in_alert;
static bool (*s_names)(const char *, char *, int);

void cell_set_names(bool (*fn)(const char *number, char *name, int cap))
{
    s_names = fn;
}

/* The contact's name for a number, or the number. */
static void who(const char *from, char *out, int cap)
{
    if (!s_names || !s_names(from, out, cap) || !out[0]) {
        snprintf(out, (size_t)cap, "%s", from);
    }
}

#define TEXT_SAID 400 /* a text as said aloud: who and what */

static void show_alert(void)
{
    if (s_in_alert) {
        return; /* after the one showing */
    }
    s_in_alert = true;
    while (s_alert_pending) {
        s_alert_pending = false;
        char title[64], name[40], shown[64];
        who(s_alert_from, name, sizeof(name));
        snprintf(title, sizeof(title), "Text from %.30s", name); /* kept in a file: English */
        snprintf(shown, sizeof(shown), tr("Text from %s"), name);
        notify_post(s_app ? s_app->name : "", title, s_alert_text); /* until it is read */
        snd_text(s_app ? s_app->name : "messages", s_alert_from); /* the contact's text tone */
        if (announce_msgs_on()) { /* Settings ▸ Speak Aloud; nothing private while locked */
            char said[TEXT_SAID];
            if (lock_active()) {
                snprintf(said, sizeof(said), "%s", tr("New text message"));
            } else {
                snprintf(said, sizeof(said), "%s. %s", shown, s_alert_text);
            }
            announce_msg(said);
        }
        if (lock_active()) { /* nothing private on the lock screen */
            ui_alert(UI_ALERT_INFO, "Messages", "New text message", "OK");
        } else if (ui_alert(UI_ALERT_INFO, shown, s_alert_text, s_app ? "Read|Later" : "OK") == 0 &&
                   s_app) {
            os_switch_app(s_app);
        }
    }
    s_in_alert = false;
}

/* A text arrived and is saved: the app hears of it, or an alert says so. */
static void tell(const char *from, const char *text)
{
    LOG_I(TAG, "text from %s", from);
    if (s_app && os_current_app() == s_app) {
        post(CELL_EV_TEXT, 0);
        return;
    }
    s_unread++;
    post(CELL_EV_TEXT, 0);
    snprintf(s_alert_from, sizeof(s_alert_from), "%s", from);
    snprintf(s_alert_text, sizeof(s_alert_text), "%.150s%s", text, strlen(text) > 150 ? "..." : "");
    s_alert_pending = cell_alerts(); /* shown by read_uart() when it is done */
    if (s_alert_pending && call_busy()) { /* in the list, quietly */
        char title[64], name[40];
        who(from, name, sizeof(name));
        snprintf(title, sizeof(title), "Text from %.30s", name);
        notify_post(s_app ? s_app->name : "", title, s_alert_text);
        s_alert_pending = false;
    }
}

/* A time stamp from the network, or now if it is clearly wrong. */
static int64_t stamp(int64_t t)
{
    int64_t now = hal_rtc_get();
    return t < 1577836800 || t > now + 86400 ? now : t; /* before 2020, or tomorrow */
}

static bool in_queue(const int16_t *q, int n, int slot)
{
    for (int i = 0; i < n; i++) {
        if (q[i] == slot) {
            return true;
        }
    }
    return false;
}

/* A slot saved already (waiting to be deleted) or noted as a part. */
static bool handled(int slot)
{
    if (in_queue(s_dels, s_del_n, slot)) {
        return true;
    }
    for (int i = 0; i < PENDS_MAX; i++) {
        for (int k = 0; s_pend[i].used && k < s_pend[i].total; k++) {
            if (s_pend[i].slot[k] == slot) {
                return true;
            }
        }
    }
    return false;
}

static void queue(int16_t *q, int *n, int slot)
{
    for (int i = 0; i < *n; i++) {
        if (q[i] == slot) {
            return;
        }
    }
    if (*n < READS_MAX) {
        q[(*n)++] = (int16_t)slot;
    }
}

/* A part read normally: saved if whole, or noted until its others come. */
static void got_message(int slot, const sms_deliver_t *d)
{
    if (d->voicemail >= 0) {
        call_voicemail(d->voicemail);
        if (d->discard || !d->text[strspn(d->text, " ")]) { /* only the news */
            queue(s_dels, &s_del_n, slot);
            return;
        }
    }
    if (d->total <= 1) {
        log_text(d->from, stamp(d->time), d->text, false, false);
        queue(s_dels, &s_del_n, slot);
        tell(d->from, d->text);
        return;
    }
    pend_t *p = NULL;
    for (int i = 0; i < PENDS_MAX && !p; i++) {
        if (s_pend[i].used && s_pend[i].ref == d->ref && s_pend[i].total == d->total &&
            sms_number_same(s_pend[i].from, d->from)) {
            p = &s_pend[i];
        }
    }
    for (int i = 0; i < PENDS_MAX && !p; i++) {
        if (!s_pend[i].used) {
            p = &s_pend[i];
            memset(p, 0, sizeof(*p));
            p->used = true;
            snprintf(p->from, sizeof(p->from), "%s", d->from);
            p->ref = d->ref;
            p->total = d->total;
            for (int k = 0; k < SMS_PARTS_MAX; k++) {
                p->slot[k] = -1;
            }
        }
    }
    if (!p || d->total > SMS_PARTS_MAX) { /* no room to wait: saved as it is */
        char t[SMS_PART_UTF8 + 16];
        snprintf(t, sizeof(t), "(%u/%u) %s", d->seq, d->total, d->text);
        log_text(d->from, stamp(d->time), t, false, false);
        queue(s_dels, &s_del_n, slot);
        tell(d->from, t);
        return;
    }
    if (d->seq == 1 || !p->time) {
        p->time = stamp(d->time);
    }
    p->slot[d->seq - 1] = (int16_t)slot;
    for (int k = 0; k < p->total; k++) {
        if (p->slot[k] < 0) {
            LOG_I(TAG, "part %u of %u from %s", d->seq, d->total, d->from);
            return;
        }
    }
    s_join = (int)(p - s_pend); /* all here: read them again in order */
    s_join_seq = 1;
    s_join_len = 0;
    A->join_text[0] = '\0';
}

static void join_part(const sms_deliver_t *d)
{
    pend_t *p = &s_pend[s_join];
    int n = (int)strlen(d->text);
    if (s_join_len + n >= JOIN_MAX) {
        n = JOIN_MAX - 1 - s_join_len; /* very long: cut (at a character) */
        while (n > 0 && (d->text[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    memcpy(A->join_text + s_join_len, d->text, (size_t)n);
    s_join_len += n;
    A->join_text[s_join_len] = '\0';
    if (++s_join_seq <= p->total) {
        return;
    }
    log_text(p->from, p->time, A->join_text, false, false);
    for (int k = 0; k < p->total; k++) {
        queue(s_dels, &s_del_n, p->slot[k]);
    }
    char from[SMS_NUM_MAX];
    snprintf(from, sizeof(from), "%s", p->from);
    p->used = false;
    s_join = -1;
    tell(from, A->join_text);
}

/* ---- Answers ---- */

static int num_after(const char *s, const char *prefix, int which)
{
    const char *p = s + strlen(prefix);
    for (int i = 0; i < which && p; i++) {
        p = strchr(p, ',');
        p = p ? p + 1 : NULL;
    }
    return p ? atoi(p) : -1;
}

static void next(void);

static void at_done(bool ok)
{
    char c[sizeof(s_at_now)];
    memcpy(c, s_at_now, sizeof(c));
    s_at_now[0] = '\0';
    call_at_done(c, ok);
}

static void setup_step_done(void)
{
    if (++s_setup >= SETUP_N) {
        s_setup_done = true;
        LOG_I(TAG, "modem ready (%s)", cell_state_text());
        post(CELL_EV_STATUS, s_state);
    }
}

static void done_ok(void)
{
    kind_t k = s_kind;
    s_kind = K_NONE;
    switch (k) {
    case K_BOOT:
        LOG_I(TAG, "modem answers");
        s_setup = 0;
        break;
    case K_SETUP:
        if (s_setup == SETUP_PIN && s_state != CELL_STARTING) {
            return; /* waiting for the PIN, or no SIM: set-up stops here */
        }
        setup_step_done();
        break;
    case K_PIN:
        post(CELL_EV_PIN, 1);
        set_state(CELL_STARTING);
        send_line(K_CPIN, "AT+CPIN?", CMD_MS); /* the SIM may take a moment */
        return;
    case K_CPIN:
        if (s_state == CELL_STARTING && !s_setup_done && s_setup == SETUP_PIN) {
            setup_step_done();
        }
        break;
    case K_CMGR:
        if (s_cur_scan && s_got_cmgr && s_scan_left > 0) {
            s_scan_left--;
        }
        s_cur_scan = false;
        if (s_got_cmgr && A->pdu[0]) {
            sms_deliver_t d;
            if (sms_decode_deliver(A->pdu, &d)) {
                if (s_join >= 0) {
                    join_part(&d);
                } else {
                    got_message(s_cur_slot, &d);
                }
            } else {
                LOG_W(TAG, "slot %d: not a text it can read; deleted", s_cur_slot);
                queue(s_dels, &s_del_n, s_cur_slot);
            }
        } else if (s_join >= 0) { /* a part went missing: give that text up */
            s_pend[s_join].used = false;
            s_join = -1;
        }
        s_cur_slot = -1;
        break;
    case K_BODY:
        if (++s_out_part > s_out_parts) {
            LOG_I(TAG, "text to %s sent", s_out_to);
            log_text(s_out_to, hal_rtc_get(), A->out_text, true, false);
            s_out_parts = 0;
            if (s_long_n && s_long_i < s_long_n) {
                start_piece(s_long_i + 1); /* the next numbered text */
            } else {
                s_long_n = 0;
            }
            post(CELL_EV_SENT, 1);
        }
        break;
    case K_CALL:
        at_done(true);
        break;
    case K_CPOF:
        s_off_pending = false;
        part_keep_on(PDA_FEAT_CELLULAR, false);
        part_keep_on_from_boot(PDA_FEAT_CELLULAR, false);
        set_state(CELL_OFF);
        return;
    default:
        break;
    }
    next();
}

static void done_error(int code)
{
    kind_t k = s_kind;
    s_kind = K_NONE;
    switch (k) {
    case K_SETUP:
        if (s_setup == SETUP_PIN) {
            if (code == 10) {
                set_state(CELL_NO_SIM);
                return;
            }
            if (code == 14) { /* SIM busy: ask again (cell_tick) */
                s_kind = K_SETUP;
                s_sent_at = hal_time_ms();
                s_timeout = BOOT_MS;
                return;
            }
            set_state(CELL_NO_SIM);
            return;
        }
        LOG_W(TAG, "%s: error %d (going on)", SETUP[s_setup], code);
        setup_step_done();
        break;
    case K_PIN:
        LOG_I(TAG, "wrong PIN");
        post(CELL_EV_PIN, 0);
        send_line(K_CPIN, "AT+CPIN?", CMD_MS); /* still PIN, or blocked now */
        return;
    case K_CPIN:
        s_kind = K_CPIN; /* not ready yet: again */
        s_sent_at = hal_time_ms();
        s_timeout = BOOT_MS;
        return;
    case K_CMGS:
    case K_BODY:
        LOG_W(TAG, "text to %s failed: error %d", s_out_to, code);
        fail_send();
        break;
    case K_CMGR:
        s_cur_slot = -1;
        if (s_join >= 0) {
            s_pend[s_join].used = false;
            s_join = -1;
        }
        break;
    case K_CALL:
        at_done(false);
        break;
    case K_CPOF:
        done_ok(); /* off anyway */
        return;
    default:
        break;
    }
    next();
}

static void fail_send(void)
{
    log_text(s_out_to, hal_rtc_get(), A->out_text, true, true);
    s_out_parts = 0;
    while (s_long_n && s_long_i < s_long_n) { /* the rest are saved as failed: Send Again */
        start_piece(s_long_i + 1);
        s_out_parts = 0;
        log_text(s_out_to, hal_rtc_get(), A->out_text, true, true);
    }
    s_long_n = 0;
    post(CELL_EV_SENT, 0);
}

static void cpin_answer(const char *v)
{
    if (!strncmp(v, "READY", 5)) {
        if (s_state == CELL_PIN || s_state == CELL_STARTING) {
            set_state(CELL_STARTING);
        }
    } else if (!strncmp(v, "SIM PIN", 7)) {
        set_state(CELL_PIN);
    } else if (!strncmp(v, "SIM PUK", 7)) {
        set_state(CELL_PUK);
    } else {
        set_state(CELL_NO_SIM);
    }
}

static void line(const char *l)
{
    if (!l[0]) {
        return;
    }
    if (s_kind == K_CMGR && s_got_cmgr && !A->pdu[0] && l[0] != '+' && strcmp(l, "OK")) {
        size_t n = strlen(l);
        if (n >= sizeof(A->pdu)) { /* longer than any PDU: not one we can read */
            strcpy(A->pdu, "-");
        } else {
            memcpy(A->pdu, l, n + 1);
        }
        return;
    }
    if (!strcmp(l, "OK")) {
        done_ok();
        return;
    }
    if (!strcmp(l, "ERROR")) {
        done_error(-1);
        return;
    }
    if (call_can() && call_line(l)) {
        return;
    }
    if (!strncmp(l, "+CSVM:", 6)) {
        const char *q = strchr(l, '"');
        if (q) {
            char num[SMS_NUM_MAX];
            snprintf(num, sizeof(num), "%.*s", (int)strcspn(q + 1, "\""), q + 1);
            call_sim_vm_number(num);
        }
        return;
    }
    if (!strncmp(l, "+CME ERROR:", 11) || !strncmp(l, "+CMS ERROR:", 11)) {
        done_error(atoi(l + 11));
        return;
    }
    if (!strncmp(l, "+CPIN:", 6)) {
        const char *v = l + 6;
        while (*v == ' ') {
            v++;
        }
        cpin_answer(v);
        return;
    }
    if (!strncmp(l, "+CMTI:", 6)) {
        const char *c = strchr(l, ',');
        if (c) {
            queue(s_reads, &s_read_n, atoi(c + 1));
        }
        return;
    }
    if (!strncmp(l, "+CPMS:", 6)) {
        /* AT+CPMS? answers "SM",used,total,...; setting it answers used,total,... */
        int f = strchr(l, '"') ? 1 : 0;
        if (f) {
            s_scan_left = num_after(l, "+CPMS:", 1);
            s_scan_total = num_after(l, "+CPMS:", 2);
            s_scan_next = 0;
            if (s_scan_left > 0) {
                LOG_I(TAG, "%d text%s waiting on the SIM", s_scan_left,
                      s_scan_left == 1 ? "" : "s");
            }
        }
        return;
    }
    if (!strncmp(l, "+CMGR:", 6)) {
        s_got_cmgr = true;
        A->pdu[0] = '\0';
        return;
    }
    if (!strncmp(l, "+CMGS:", 6)) {
        return; /* the network's reference: OK follows */
    }
    if (!strncmp(l, "+CSQ:", 5)) {
        int b = cell_bars_of_csq(atoi(l + 5));
        if (b != s_bars) {
            s_bars = b;
            post(CELL_EV_STATUS, s_state);
        }
        return;
    }
    if (!strncmp(l, "+COPS:", 6)) {
        const char *q = strchr(l, '"');
        s_oper[0] = '\0';
        if (q) {
            const char *e = strchr(q + 1, '"');
            int n = e ? (int)(e - q - 1) : 0;
            n = n < CELL_OPER_MAX - 1 ? n : CELL_OPER_MAX - 1;
            memcpy(s_oper, q + 1, (size_t)n);
            s_oper[n] = '\0';
        }
        post(CELL_EV_STATUS, s_state);
        return;
    }
    if (!strncmp(l, "+CIREG:", 7) || !strncmp(l, "+CIREGU:", 8)) {
        /* the answer to AT+CIREG? is "n,reg_info[,ext_info]"; by itself just "reg_info" */
        bool u = l[6] == 'U';
        int ims = num_after(l, u ? "+CIREGU:" : "+CIREG:", u ? 0 : 1);
        ims = ims == 1;
        if (ims != s_ims) {
            s_ims = ims;
            LOG_I(TAG, "VoLTE %s", ims ? "registered" : "not registered");
            post(CELL_EV_STATUS, s_state);
        }
        return;
    }
    if (!strncmp(l, "+CREG:", 6) || !strncmp(l, "+CEREG:", 7)) {
        bool e = l[2] == 'E'; /* +CEREG */
        const char *prefix = e ? "+CEREG:" : "+CREG:";
        /* the answer to AT+CREG? is "n,stat"; by itself (n = 1) just "stat" */
        int stat = num_after(l, prefix, strchr(l, ',') ? 1 : 0);
        if (e) {
            s_cereg = stat;
        } else {
            s_creg = stat;
        }
        if (stat == 1 || stat == 5 || s_state == CELL_READY) {
            s_want_csq = true; /* and the operator, which may have changed */
            s_want_reg = stat == 1 || stat == 5;
        }
        update_reg();
        return;
    }
    if (!strcmp(l, "RDY")) {    /* the modem started (again) */
        if (s_kind == K_BOOT) { /* it was still starting: ask now */
            send_line(K_BOOT, "AT", BOOT_MS);
        } else if (s_state != CELL_STARTING || s_setup > 0) {
            LOG_I(TAG, "modem restarted");
            start();
        }
        return;
    }
    /* SMS DONE, PB DONE, RING, +CGEV...: not for us */
}

/* The next piece of work, if nothing is waiting. */
static void next(void)
{
    if (s_kind != K_NONE || !part_powered(PDA_FEAT_CELLULAR) || !cell_present()) {
        return;
    }
    if (s_off_pending) {
        send_line(K_CPOF, "AT+CPOF", OFF_MS);
        return;
    }
    if (s_at_n > 0 && s_state >= CELL_NO_SIM && s_state <= CELL_READY) {
        memcpy(s_at_now, s_at[0], sizeof(s_at_now));
        memmove(s_at, s_at + 1, (size_t)(--s_at_n) * sizeof(s_at[0]));
        send_line(K_CALL, s_at_now, CALL_MS);
        return;
    }
    if (s_state == CELL_PIN || s_state == CELL_PUK || s_state == CELL_NO_SIM ||
        s_state == CELL_FAILED) {
        return;
    }
    if (!s_setup_done) {
        if (s_setup == SETUP_PIN + 1 && s_state == CELL_STARTING) {
            set_state(CELL_SEARCHING); /* the SIM is ready: the network next */
        }
        send_line(K_SETUP, SETUP[s_setup], CMD_MS);
        return;
    }
    if (s_join >= 0) {
        char c[24];
        s_cur_slot = s_pend[s_join].slot[s_join_seq - 1];
        snprintf(c, sizeof(c), "AT+CMGR=%d", s_cur_slot);
        send_line(K_CMGR, c, CMD_MS);
        return;
    }
    if (s_read_n > 0) {
        s_cur_slot = s_reads[0];
        memmove(s_reads, s_reads + 1, (size_t)(--s_read_n) * sizeof(s_reads[0]));
        if (handled(s_cur_slot)) {
            s_cur_slot = -1;
            next();
            return;
        }
        char c[24];
        snprintf(c, sizeof(c), "AT+CMGR=%d", s_cur_slot);
        send_line(K_CMGR, c, CMD_MS);
        return;
    }
    while (s_scan_left > 0 && s_scan_next < s_scan_total) { /* texts waiting at start */
        int slot = s_scan_next++;
        if (handled(slot)) {
            s_scan_left--;
            continue;
        }
        char c[24];
        s_cur_slot = slot;
        s_cur_scan = true;
        snprintf(c, sizeof(c), "AT+CMGR=%d", slot);
        send_line(K_CMGR, c, CMD_MS);
        return;
    }
    if (s_del_n > 0) {
        char c[24];
        snprintf(c, sizeof(c), "AT+CMGD=%d", s_dels[0]);
        memmove(s_dels, s_dels + 1, (size_t)(--s_del_n) * sizeof(s_dels[0]));
        send_line(K_CMGD, c, CMD_MS);
        return;
    }
    if (s_out_parts > 0 && s_state == CELL_READY) {
        A->out_pdu[0] = '\0';
        if (!sms_encode_submit(s_out_to, A->out_text, s_out_part, s_out_ref, A->out_pdu,
                               sizeof(A->out_pdu), &s_out_len)) {
            fail_send();
            next();
            return;
        }
        char c[24];
        snprintf(c, sizeof(c), "AT+CMGS=%d", s_out_len);
        send_line(K_CMGS, c, CMD_MS);
        return;
    }
    if (s_want_reg) {
        s_want_reg = false;
        send_line(K_COPS, "AT+COPS?", CMD_MS);
        return;
    }
    if (s_want_csq) {
        s_want_csq = false;
        send_line(K_CSQ, "AT+CSQ", CMD_MS);
        return;
    }
}

void cell_at(const char *cmd)
{
    if (s_at_n == ATS_MAX) {
        LOG_W(TAG, "too many commands: %s is left out", cmd);
        return;
    }
    snprintf(s_at[s_at_n++], sizeof(s_at[0]), "%s", cmd);
    next();
}

/* The "> " prompt: the PDU and Ctrl-Z. */
static void prompt(void)
{
    part_uart_write(PDA_FEAT_CELLULAR, (const uint8_t *)A->out_pdu, (int)strlen(A->out_pdu));
    part_uart_write(PDA_FEAT_CELLULAR, (const uint8_t *)"\x1A", 1);
    s_kind = K_BODY;
    s_sent_at = hal_time_ms();
    s_timeout = SEND_MS;
}

static void read_uart(void)
{
    uint8_t buf[64];
    int n;
    while ((n = part_uart_read(PDA_FEAT_CELLULAR, buf, sizeof(buf))) > 0) {
        for (int i = 0; i < n; i++) {
            char c = (char)buf[i];
            if (c == '>' && s_line_n == 0 && s_kind == K_CMGS) {
                prompt();
                continue;
            }
            if (c == '\r' || c == '\n') {
                A->line[s_line_n] = '\0';
                s_line_n = 0;
                line(A->line);
                continue;
            }
            if (c == ' ' && s_line_n == 0 && s_kind == K_BODY) {
                continue; /* the space after the prompt */
            }
            if (s_line_n < LINE_MAX - 1) {
                A->line[s_line_n++] = c;
            }
        }
    }
    next();
    if (s_alert_pending && !call_busy()) { /* not over a call: the list has it */
        show_alert();
    }
    call_show(); /* somebody is calling */
}

/* ---- The app's side ---- */

void cell_set_on(bool on)
{
    cfg_set_bool("cell.on", on);
    if (!cell_present() || !A) {
        return;
    }
    if (on) {
        s_off_pending = false;
        part_keep_on_from_boot(PDA_FEAT_CELLULAR, true);
        if (part_powered(PDA_FEAT_CELLULAR)) {
            start();
        } else {
            s_need_start = true;
            part_keep_on(PDA_FEAT_CELLULAR, true); /* EXP_EV_READY starts it */
        }
    } else {
        if (s_out_parts > 0) {
            fail_send();
        }
        if (part_powered(PDA_FEAT_CELLULAR) && s_state != CELL_FAILED) {
            s_off_pending = true; /* AT+CPOF first, so it leaves the network properly */
            if (s_kind == K_NONE) {
                next();
            }
        } else {
            part_keep_on(PDA_FEAT_CELLULAR, false);
            part_keep_on_from_boot(PDA_FEAT_CELLULAR, false);
            set_state(CELL_OFF);
        }
    }
    post(CELL_EV_STATUS, s_state);
}

bool cell_enter_pin(const char *pin)
{
    if (cell_state() != CELL_PIN || s_kind != K_NONE || !pin[0] || strlen(pin) > 8) {
        return false;
    }
    for (const char *p = pin; *p; p++) {
        if (*p < '0' || *p > '9') {
            return false;
        }
    }
    char c[32];
    snprintf(c, sizeof(c), "AT+CPIN=\"%s\"", pin);
    send_line(K_PIN, c, CMD_MS);
    return true;
}

int cell_texts_needed(const char *text)
{
    size_t len = strlen(text);
    if (len <= CELL_TEXT_MAX && sms_parts(text, NULL, NULL) > 0) {
        return 1;
    }
    return len <= CELL_LONG_MAX ? sms_pieces(text, CELL_TEXT_MAX) : 0;
}

/* Numbered text i of s_long_n into out_text, ready to go part by part. */
static bool start_piece(int i)
{
    int at = 0, len = 0;
    if (!sms_piece(A->long_text, CELL_TEXT_MAX, s_long_n, i, &at, &len)) {
        return false;
    }
    int lab = snprintf(A->out_text, sizeof(A->out_text), "(%d/%d) ", i, s_long_n);
    memcpy(A->out_text + lab, A->long_text + at, (size_t)len);
    A->out_text[lab + len] = '\0';
    while (lab + len > lab && (A->out_text[lab + len - 1] == ' ' || A->out_text[lab + len - 1] == '\n')) {
        A->out_text[lab + --len] = '\0'; /* the space it ends after */
    }
    s_long_i = i;
    s_out_parts = sms_parts(A->out_text, NULL, NULL);
    s_out_part = 1;
    s_out_ref = (uint8_t)(s_out_ref + 1 + (hal_time_ms() & 7));
    LOG_I(TAG, "sending to %s: text %d of %d (%d part%s)", s_out_to, i, s_long_n, s_out_parts,
          s_out_parts == 1 ? "" : "s");
    return s_out_parts > 0;
}

bool cell_send_long(const char *number, const char *text)
{
    char num[SMS_NUM_MAX];
    sms_number_clean(number, num, sizeof(num));
    int n = cell_texts_needed(text);
    if (n == 1) {
        return cell_send(number, text);
    }
    if (cell_state() != CELL_READY || s_out_parts > 0 || !num[0] || n == 0) {
        return false;
    }
    snprintf(s_out_to, sizeof(s_out_to), "%s", num);
    snprintf(A->long_text, sizeof(A->long_text), "%s", text);
    s_long_n = n;
    if (!start_piece(1)) {
        s_long_n = 0;
        s_out_parts = 0;
        return false;
    }
    next();
    return true;
}

bool cell_send(const char *number, const char *text)
{
    char num[SMS_NUM_MAX];
    sms_number_clean(number, num, sizeof(num));
    if (cell_state() != CELL_READY || s_out_parts > 0 || !num[0] || strlen(text) > CELL_TEXT_MAX) {
        return false;
    }
    int parts = sms_parts(text, NULL, NULL);
    if (parts == 0) {
        return false;
    }
    snprintf(s_out_to, sizeof(s_out_to), "%s", num);
    snprintf(A->out_text, sizeof(A->out_text), "%s", text);
    s_out_parts = parts;
    s_out_part = 1;
    s_out_ref = (uint8_t)(s_out_ref + 1 + (hal_time_ms() & 7));
    LOG_I(TAG, "sending to %s (%d part%s)", s_out_to, parts, parts == 1 ? "" : "s");
    next();
    return true;
}

void cell_watch(bool on)
{
    s_watch = on;
    if (on && A && cell_present()) {
        s_watch_at = hal_time_ms();
        s_want_csq = true;
        next();
    }
}

/* ---- The OS's side ---- */

void cell_init(void)
{
    size_t size;
    void *p = hal_cell_area(&size);
    A = size >= sizeof(area_t) ? (area_t *)p : NULL;
    if (!A) {
        LOG_W(TAG, "no memory for the cellular module (needs %u bytes)", (unsigned)sizeof(area_t));
    }
    s_state = CELL_NONE;
    s_off_pending = false;
    s_out_parts = s_long_n = 0;
    s_unread = 0;
    reset();
    /* Cellular on: the modem was left on while the device was off (texts wake it). */
    part_keep_on_from_boot(PDA_FEAT_CELLULAR, cell_on());
}

bool cell_handle(const evt_t *e)
{
    if (!part_news(e)) {
        return false;
    }
    if (part_event(e, PDA_FEAT_CELLULAR) == EXP_EV_REMOVED) {
        if (s_state != CELL_NONE) {
            LOG_I(TAG, "module taken out");
            if (s_out_parts > 0) {
                fail_send();
            }
            reset();
            s_off_pending = false;
            s_state = CELL_NONE;
            post(CELL_EV_STATUS, 0);
        }
        return false;
    }
    if (!cell_present() || !A) {
        return false;
    }
    switch (part_event(e, PDA_FEAT_CELLULAR)) {
    case EXP_EV_READY:
        if (part_src(PDA_FEAT_CELLULAR) != s_from) { /* another modem: from the beginning */
            s_from = part_src(PDA_FEAT_CELLULAR);
            if (s_out_parts > 0) {
                fail_send();
            }
            reset();
            s_off_pending = false;
            s_state = CELL_NONE;
        }
        if (!cell_on()) {
            set_state(CELL_OFF);
            part_keep_on_from_boot(PDA_FEAT_CELLULAR, false);
            return false;
        }
        if (!part_powered(PDA_FEAT_CELLULAR)) {
            s_need_start = true;
            part_keep_on(PDA_FEAT_CELLULAR, true); /* EXP_EV_READY again once it is on */
            return false;
        }
        part_keep_on(PDA_FEAT_CELLULAR, true);
        if (s_need_start || s_state == CELL_NONE || s_state == CELL_OFF || s_state == CELL_FAILED) {
            s_need_start = false;
            start();
        }
        return false;
    case HAL_EXP_EV_UART:
        read_uart();
        return true;
    case HAL_EXP_EV_INT: /* the modem's RI: a text (the +CMTI line follows) */
        return true;
    default:
        return false;
    }
}

int32_t cell_wait_ms(void)
{
    uint64_t now = hal_time_ms(), due = 0;
    if (s_kind != K_NONE) {
        due = s_sent_at + s_timeout;
    } else if (s_watch && s_state == CELL_READY) {
        due = s_watch_at + CELL_WATCH_MS;
    } else {
        return -1;
    }
    return now >= due ? 0 : (int32_t)(due - now);
}

void cell_tick(void)
{
    if (!cell_present() || cell_wait_ms() != 0) {
        return;
    }
    if (s_kind == K_NONE) { /* watching: the signal again */
        s_watch_at = hal_time_ms();
        s_want_csq = true;
        next();
        return;
    }
    kind_t k = s_kind;
    s_kind = K_NONE;
    switch (k) {
    case K_BOOT:
        if (++s_boot_tries > BOOT_TRIES) {
            LOG_W(TAG, "the modem does not answer");
            set_state(CELL_FAILED);
            return;
        }
        send_line(K_BOOT, "AT", BOOT_MS);
        return;
    case K_SETUP:
    case K_CPIN:
        if (++s_retries > 10) {
            LOG_W(TAG, "set-up stopped: no answer");
            set_state(CELL_FAILED);
            return;
        }
        send_line(k, k == K_SETUP ? SETUP[s_setup] : "AT+CPIN?", CMD_MS); /* again */
        return;
    case K_CPOF:
        done_ok(); /* off anyway */
        return;
    case K_CMGS:
    case K_BODY:
        LOG_W(TAG, "text to %s: no answer", s_out_to);
        fail_send();
        break;
    case K_CMGR:
        s_cur_slot = -1;
        break;
    case K_PIN:
        post(CELL_EV_PIN, 0);
        break;
    case K_CALL:
        at_done(false);
        break;
    default:
        break;
    }
    LOG_W(TAG, "no answer to a command");
    next();
}
