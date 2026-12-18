/*
 * linknet.c — PDA Link over Wi-Fi (linknet.h, docs/link.md "Over Wi-Fi").
 *
 * One connection at a time. Frames are a u32 little-endian length and that many bytes. Before
 * a session they are plain PDA-LINK messages (pair, pair-nonce, pair-done, session); after
 * "session" every frame is sealed (os/linksec.c) and holds an ordinary request for os/link.c,
 * answered through this module's transport. The computer sends one request at a time and
 * waits for its answer, so frames that come early wait in the buffer.
 *
 * Remembered computers are in /flash/linkpc.txt: "device <id>" (this device's), then one
 * "pc <id> <key> <name>" line each, ids and keys in hex. The keys are secrets, kept like the
 * Wi-Fi passwords in /flash/wifi.json.
 */
#include "os/linknet.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "os/bt.h"
#include "os/cfg.h"
#include "os/crypto.h"
#include "os/fs.h"
#include "os/link.h"

#define TAG       "linknet"
#define PC_FILE   "/flash/linkpc.txt"
#define FRAME_MAX (LINKNET_MAX + LINKSEC_TAG)

typedef struct {
    char id[2 * LINKSEC_ID + 1];
    char name[LINKNET_NAME];
    uint8_t key[LINKSEC_KEY];
} pc_t;

static pc_t s_pcs[LINKNET_PCS];
static int s_npcs;
static char s_dev_id[2 * LINKSEC_ID + 1];
static bool s_loaded, s_listening;

enum { C_NONE, C_PLAIN, C_PAIR_KEYS, C_PAIR_CODE, C_SESSION };
static int s_h = -1;
static int s_state;
static char s_peer_id[2 * LINKSEC_ID + 1], s_peer_name[LINKNET_NAME];

static uint8_t *s_in, *s_msg, *s_out; /* in hal_linknet_area() */
static int s_in_len, s_msg_len, s_out_len, s_out_sent;
static bool s_waiting; /* a request is being answered: later frames wait */
static bool s_pumping;

static linksec_pair_t s_pair;
static linksec_session_t s_sess;
static bool s_pair_open, s_pc_done, s_user_said, s_user_match;
static bool s_refused; /* the device's user said no before the computer's pair-done came */
static uint32_t s_code;

/* ---- Remembered computers --------------------------------------------------------------- */

static void save(void)
{
    static char buf[LINKNET_PCS * 160 + 64];
    int n = snprintf(buf, sizeof(buf), "device %s\n", s_dev_id);
    for (int i = 0; i < s_npcs; i++) {
        char key[2 * LINKSEC_KEY + 1];
        linksec_hex(s_pcs[i].key, LINKSEC_KEY, key);
        n += snprintf(buf + n, sizeof(buf) - (size_t)n, "pc %s %s %s\n", s_pcs[i].id, key,
                      s_pcs[i].name);
        crypto_wipe(key, sizeof(key));
    }
    if (fs_write_file(PC_FILE, buf, n) < 0) {
        LOG_W(TAG, "could not save %s", PC_FILE);
    }
    crypto_wipe(buf, sizeof(buf));
}

static void load(void)
{
    if (s_loaded) {
        return;
    }
    s_loaded = true;
    static char buf[LINKNET_PCS * 160 + 64];
    int len = fs_read_file(PC_FILE, buf, sizeof(buf));
    for (char *line = len > 0 ? buf : NULL; line && *line;) {
        char *nl = strchr(line, '\n');
        if (nl) {
            *nl = '\0';
        }
        uint8_t id[LINKSEC_ID];
        if (!strncmp(line, "device ", 7) && linksec_unhex(line + 7, id, LINKSEC_ID)) {
            snprintf(s_dev_id, sizeof(s_dev_id), "%s", line + 7);
        } else if (!strncmp(line, "pc ", 3) && s_npcs < LINKNET_PCS && strlen(line) > 3 + 16 + 1 + 64) {
            pc_t *p = &s_pcs[s_npcs];
            char idh[2 * LINKSEC_ID + 1], keyh[2 * LINKSEC_KEY + 1];
            memcpy(idh, line + 3, 16);
            idh[16] = '\0';
            memcpy(keyh, line + 20, 64);
            keyh[64] = '\0';
            if (line[19] == ' ' && linksec_unhex(idh, id, LINKSEC_ID) &&
                linksec_unhex(keyh, p->key, LINKSEC_KEY)) {
                snprintf(p->id, sizeof(p->id), "%s", idh);
                snprintf(p->name, sizeof(p->name), "%s", line[84] == ' ' ? line + 85 : "");
                s_npcs++;
            }
            crypto_wipe(keyh, sizeof(keyh));
        }
        line = nl ? nl + 1 : NULL;
    }
    crypto_wipe(buf, sizeof(buf));
    if (!s_dev_id[0]) { /* the first time: this device's id */
        uint8_t id[LINKSEC_ID];
        crypto_random(id, sizeof(id));
        linksec_hex(id, LINKSEC_ID, s_dev_id);
        save();
    }
}

static pc_t *find_pc(const char *id)
{
    for (int i = 0; i < s_npcs; i++) {
        if (!strcmp(s_pcs[i].id, id)) {
            return &s_pcs[i];
        }
    }
    return NULL;
}

int linknet_pcs(linknet_pc_t *out, int max)
{
    load();
    int n = 0;
    for (int i = 0; i < s_npcs && n < max; i++, n++) {
        memcpy(out[n].id, s_pcs[i].id, sizeof(out[n].id)); /* the same size */
        snprintf(out[n].name, sizeof(out[n].name), "%s", s_pcs[i].name);
    }
    return n;
}

static void drop(void);

void linknet_forget(const char *id)
{
    load();
    for (int i = 0; i < s_npcs; i++) {
        if (!strcmp(s_pcs[i].id, id)) {
            crypto_wipe(&s_pcs[i], sizeof(s_pcs[i]));
            memmove(&s_pcs[i], &s_pcs[i + 1], sizeof(pc_t) * (size_t)(s_npcs - i - 1));
            s_npcs--;
            save();
            if (s_h >= 0 && !strcmp(s_peer_id, id)) {
                drop(); /* it is connected: no longer */
            }
            return;
        }
    }
}

/* ---- Sending ------------------------------------------------------------------------------ */

static void flush(void)
{
    while (s_h >= 0 && s_out_sent < s_out_len) {
        int n = hal_net_write(s_h, s_out + s_out_sent, s_out_len - s_out_sent);
        if (n <= 0) {
            if (n < 0) {
                drop();
            }
            return; /* the rest after HAL_NET_EV_SENT */
        }
        s_out_sent += n;
    }
}

/* Sends s_msg's first len bytes, sealed once the session is open. */
static void send_msg(int len)
{
    if (s_h < 0 || len <= 0 || s_out_sent < s_out_len) {
        return;
    }
    int n = s_state == C_SESSION ? linksec_seal(&s_sess, s_msg, len, s_out + 4)
                                 : (memcpy(s_out + 4, s_msg, (size_t)len), len);
    s_out[0] = (uint8_t)n;
    s_out[1] = (uint8_t)(n >> 8);
    s_out[2] = (uint8_t)(n >> 16);
    s_out[3] = (uint8_t)(n >> 24);
    s_out_len = n + 4;
    s_out_sent = 0;
    flush();
}

static void pump(void);

/* Takes what has arrived, a request at a time. The HAL tells of new bytes only once its
 * buffer has been emptied, so after an answer this reads on. */
static void read_more(void)
{
    while (s_h >= 0) {
        pump();
        int room = FRAME_MAX + 4 - s_in_len;
        if (s_h < 0 || s_waiting || room <= 0) {
            return;
        }
        int n = hal_net_read(s_h, s_in + s_in_len, room);
        if (n < 0) {
            drop();
            return;
        }
        if (n == 0) {
            return;
        }
        s_in_len += n;
    }
}

/* The transport os/link.c answers through. */
static uint8_t *tp_request(int *len)
{
    *len = s_msg_len;
    return s_h >= 0 ? s_msg : NULL;
}

static void tp_reply(int len)
{
    if (len > 0) {
        send_msg(len);
    }
    s_waiting = false;
    if (!s_pumping) {
        read_more(); /* a frame that came meanwhile */
    }
}

static bool tp_connected(void)
{
    return s_h >= 0 && s_state == C_SESSION;
}

static const link_tp_t k_wifi = {tp_request, tp_reply, LINKNET_MAX, tp_connected, true};

/* ---- Pairing and sessions ----------------------------------------------------------------- */

static void reply_error(const char *error, const char *message)
{
    send_msg(link_reply_error(s_msg, LINKNET_MAX, error, message));
}

static void post(int ev, int value)
{
    evt_post_ctl(EVT_LINKNET, (unsigned)ev, value);
}

static void end_pairing(void)
{
    linksec_pair_end(&s_pair);
    s_pc_done = s_user_said = s_user_match = false;
    if (s_state == C_PAIR_KEYS || s_state == C_PAIR_CODE) {
        s_state = C_PLAIN;
    }
}

/* Both said yes: remembered, and the computer told. */
static void finish_pairing(void)
{
    pc_t *p = find_pc(s_peer_id);
    if (!p) {
        if (s_npcs == LINKNET_PCS) { /* the oldest goes */
            memmove(&s_pcs[0], &s_pcs[1], sizeof(pc_t) * (LINKNET_PCS - 1));
            s_npcs--;
        }
        p = &s_pcs[s_npcs++];
    }
    snprintf(p->id, sizeof(p->id), "%s", s_peer_id);
    snprintf(p->name, sizeof(p->name), "%s", s_peer_name);
    linksec_pair_key(&s_pair, p->key);
    save();
    LOG_I(TAG, "paired with %s", s_peer_name);
    link_out_t o;
    link_reply_begin(&o, s_msg, LINKNET_MAX, true);
    link_reply_header(&o, "device-id", s_dev_id);
    send_msg(link_reply_end(&o, NULL, 0));
    s_waiting = false;
    end_pairing();
    post(LINKNET_EV_PAIRED, 1);
    if (!s_pumping) {
        read_more();
    }
}

static void refuse_pairing(void)
{
    s_refused = !s_pc_done && (s_state == C_PAIR_KEYS || s_state == C_PAIR_CODE);
    if (s_pc_done) {
        reply_error("refused", "The codes were not the same, or pairing was cancelled.");
        s_waiting = false;
    }
    bool was = s_state == C_PAIR_KEYS || s_state == C_PAIR_CODE;
    end_pairing();
    if (was) {
        post(LINKNET_EV_PAIRED, 0);
    }
}

/* Copies a header's value; names lose control characters. */
static bool header(const uint8_t *m, int len, const char *key, char *out, int cap)
{
    if (!link_header(m, len, key, out, cap)) {
        return false;
    }
    for (char *c = out; *c; c++) {
        *c = (unsigned char)*c < ' ' ? ' ' : *c;
    }
    return true;
}

static void plain_request(const uint8_t *m, int len)
{
    char op[16] = "", val[80];
    if (len < 11 || memcmp(m, "PDA-LINK ", 9) != 0 || !header(m, len, "op", op, sizeof(op))) {
        reply_error("bad-request", NULL);
        return;
    }
    if (!strcmp(op, "hello")) { /* before a session: who this is, nothing more */
        link_out_t o;
        link_reply_begin(&o, s_msg, LINKNET_MAX, true);
        link_reply_header(&o, "name", bt_name());
        link_reply_header(&o, "device-id", s_dev_id);
        link_reply_int(&o, "api", LINK_VERSION);
        send_msg(link_reply_end(&o, NULL, 0));
    } else if (!strcmp(op, "pair")) {
        uint8_t key[LINKSEC_KEY], id[LINKSEC_ID], rnd[LINKSEC_RANDOM];
        if (!s_pair_open) {
            reply_error("refused", "On the Almanac, open Settings, Desktop Sync, Pair Computer.");
            return;
        }
        if (!header(m, len, "key", val, sizeof(val)) || !linksec_unhex(val, key, LINKSEC_KEY) ||
            !header(m, len, "client-id", s_peer_id, sizeof(s_peer_id)) ||
            !linksec_unhex(s_peer_id, id, LINKSEC_ID)) {
            reply_error("bad-request", "key or client-id missing");
            return;
        }
        if (!header(m, len, "client", s_peer_name, sizeof(s_peer_name)) || !s_peer_name[0]) {
            snprintf(s_peer_name, sizeof(s_peer_name), "Computer");
        }
        end_pairing();
        s_refused = false;
        crypto_random(rnd, sizeof(rnd));
        linksec_pair_begin(&s_pair, true, rnd);
        crypto_wipe(rnd, sizeof(rnd));
        if (!linksec_pair_peer(&s_pair, key)) {
            reply_error("bad-request", "a bad key");
            return;
        }
        s_state = C_PAIR_KEYS;
        char pub[2 * LINKSEC_KEY + 1], commit[65];
        linksec_hex(s_pair.pub, LINKSEC_KEY, pub);
        linksec_hex(s_pair.commit, 32, commit);
        link_out_t o;
        link_reply_begin(&o, s_msg, LINKNET_MAX, true);
        link_reply_header(&o, "key", pub);
        link_reply_header(&o, "commit", commit);
        link_reply_header(&o, "device-id", s_dev_id);
        link_reply_header(&o, "name", bt_name());
        send_msg(link_reply_end(&o, NULL, 0));
    } else if (!strcmp(op, "pair-nonce")) {
        uint8_t nonce[LINKSEC_NONCE];
        if (s_state != C_PAIR_KEYS || !header(m, len, "nonce", val, sizeof(val)) ||
            !linksec_unhex(val, nonce, LINKSEC_NONCE) || !linksec_pair_nonce(&s_pair, nonce)) {
            reply_error("bad-request", "pair first");
            return;
        }
        s_state = C_PAIR_CODE;
        s_code = linksec_pair_code(&s_pair);
        char n[2 * LINKSEC_NONCE + 1];
        linksec_hex(s_pair.nonce, LINKSEC_NONCE, n);
        link_out_t o;
        link_reply_begin(&o, s_msg, LINKNET_MAX, true);
        link_reply_header(&o, "nonce", n);
        send_msg(link_reply_end(&o, NULL, 0));
        post(LINKNET_EV_CODE, 0);
    } else if (!strcmp(op, "pair-done")) {
        if (s_state != C_PAIR_CODE && s_refused) {
            s_refused = false;
            reply_error("refused", "Pairing was cancelled on the Almanac.");
            return;
        }
        if (s_state != C_PAIR_CODE) {
            reply_error("bad-request", "pair first");
            return;
        }
        s_pc_done = true;
        s_waiting = true; /* answered when the user taps Pair or Cancel */
        if (s_user_said) {
            if (s_user_match) {
                finish_pairing();
            } else {
                refuse_pairing();
            }
        }
    } else if (!strcmp(op, "session")) {
        uint8_t nc[LINKSEC_NONCE], nd[LINKSEC_NONCE];
        pc_t *p = header(m, len, "client-id", val, sizeof(val)) ? find_pc(val) : NULL;
        if (!p) {
            reply_error("not-paired", "This Almanac does not know this computer: pair again.");
            return;
        }
        if (!header(m, len, "nonce", val, sizeof(val)) || !linksec_unhex(val, nc, LINKSEC_NONCE)) {
            reply_error("bad-request", "nonce missing");
            return;
        }
        crypto_random(nd, sizeof(nd));
        char n[2 * LINKSEC_NONCE + 1];
        linksec_hex(nd, LINKSEC_NONCE, n);
        link_out_t o;
        link_reply_begin(&o, s_msg, LINKNET_MAX, true);
        link_reply_header(&o, "nonce", n);
        link_reply_header(&o, "device-id", s_dev_id);
        link_reply_header(&o, "name", bt_name());
        send_msg(link_reply_end(&o, NULL, 0)); /* the last plain message */
        linksec_session(&s_sess, p->key, nc, nd, true);
        memcpy(s_peer_id, p->id, sizeof(s_peer_id)); /* the same size */
        snprintf(s_peer_name, sizeof(s_peer_name), "%s", p->name);
        s_state = C_SESSION;
        LOG_I(TAG, "session with %s", p->name);
        post(LINKNET_EV_STATE, s_listening); /* its name is known now */
    } else {
        reply_error("not-paired", "Start a session first.");
    }
}

/* Handles the frames that have arrived, one request at a time. */
static void pump(void)
{
    s_pumping = true;
    while (s_h >= 0 && !s_waiting && s_in_len >= 4) {
        uint32_t n = s_in[0] | (uint32_t)s_in[1] << 8 | (uint32_t)s_in[2] << 16 |
                     (uint32_t)s_in[3] << 24;
        if (n == 0 || n > FRAME_MAX) {
            LOG_W(TAG, "a frame of %lu bytes: dropped", (unsigned long)n);
            drop();
            break;
        }
        if (s_in_len < (int)n + 4) {
            break;
        }
        if (s_state == C_SESSION) {
            int len = linksec_open(&s_sess, s_in + 4, (int)n, s_msg);
            if (len < 0) {
                LOG_W(TAG, "a message that does not open: dropped");
                drop();
                break;
            }
            s_msg_len = len;
            s_waiting = true;
            memmove(s_in, s_in + 4 + n, (size_t)(s_in_len - 4 - (int)n));
            s_in_len -= 4 + (int)n;
            link_serve(&k_wifi); /* answers now, or later (sync-start) */
        } else {
            if (n > LINKNET_MAX) {
                drop();
                break;
            }
            memcpy(s_msg, s_in + 4, n);
            s_msg_len = (int)n;
            memmove(s_in, s_in + 4 + n, (size_t)(s_in_len - 4 - (int)n));
            s_in_len -= 4 + (int)n;
            plain_request(s_msg, s_msg_len);
        }
    }
    s_pumping = false;
}

static void drop(void)
{
    if (s_h < 0) {
        return;
    }
    bool was_session = s_state == C_SESSION;
    bool was_pairing = s_state == C_PAIR_KEYS || s_state == C_PAIR_CODE;
    hal_net_close(s_h);
    s_h = -1;
    end_pairing();
    linksec_session_end(&s_sess);
    s_state = C_NONE;
    s_in_len = s_out_len = s_out_sent = s_msg_len = 0;
    s_waiting = false;
    LOG_I(TAG, "%s left", s_peer_name[0] ? s_peer_name : "the computer");
    (void)was_session;
    if (was_pairing) {
        post(LINKNET_EV_PAIRED, 0);
    }
    post(LINKNET_EV_GONE, 0);
    s_refused = false;
}

/* ---- Listening ---------------------------------------------------------------------------- */

static bool buffers(void)
{
    if (s_in) {
        return true;
    }
    size_t size;
    uint8_t *a = hal_linknet_area(&size);
    if (size < (size_t)(3 * (FRAME_MAX + 4))) {
        return false;
    }
    s_in = a;
    s_msg = a + FRAME_MAX + 4;
    s_out = s_msg + FRAME_MAX + 4;
    return true;
}

static void update(void)
{
    bool want = linknet_enabled() && hal_wifi_state() == HAL_WIFI_CONNECTED && buffers();
    if (want == s_listening) {
        return;
    }
    if (want) {
        load();
        int rc = hal_net_listen(LINKNET_PORT);
        if (rc != HAL_NET_OK) {
            LOG_W(TAG, "cannot listen on port %d (%d)", LINKNET_PORT, rc);
            return;
        }
        char txt[48];
        int n = snprintf(txt, sizeof(txt), "id=%s", s_dev_id) + 1;
        n += snprintf(txt + n, sizeof(txt) - (size_t)n, "v=1") + 1;
        txt[n] = '\0';
        hal_net_advertise(bt_name(), LINKNET_SERVICE, LINKNET_PORT, txt);
        s_listening = true;
        LOG_I(TAG, "listening on port %d", LINKNET_PORT);
    } else {
        drop();
        hal_net_unlisten();
        hal_net_advertise(NULL, NULL, 0, NULL);
        s_listening = false;
        LOG_I(TAG, "not listening");
    }
    post(LINKNET_EV_STATE, s_listening);
}

void linknet_init(void)
{
    update();
}

bool linknet_enabled(void)
{
    return cfg_get_bool("wifisync.on", false);
}

void linknet_set_enabled(bool on)
{
    cfg_set_bool("wifisync.on", on);
    cfg_save();
    update();
}

bool linknet_listening(void)
{
    return s_listening;
}

bool linknet_connected(char *name, int cap)
{
    if (s_h < 0) {
        return false;
    }
    if (name) {
        snprintf(name, (size_t)cap, "%s", s_peer_name[0] ? s_peer_name : "Computer");
    }
    return true;
}

void linknet_pairing(bool open)
{
    s_pair_open = open;
    if (!open && (s_state == C_PAIR_KEYS || s_state == C_PAIR_CODE)) {
        refuse_pairing();
    }
}

bool linknet_pairing_code(uint32_t *code, char *name, int cap)
{
    if (s_state != C_PAIR_CODE) {
        return false;
    }
    *code = s_code;
    snprintf(name, (size_t)cap, "%s", s_peer_name);
    return true;
}

void linknet_pairing_answer(bool match)
{
    if (s_state != C_PAIR_CODE) {
        return;
    }
    s_user_said = true;
    s_user_match = match;
    if (!match) {
        refuse_pairing();
    } else if (s_pc_done) {
        finish_pairing();
    }
}

bool linknet_handle(const evt_t *e)
{
    if (e->type == EVT_WIFI) {
        update();
        return false; /* others want it too */
    }
    if (e->type != EVT_NET) {
        return false;
    }
    int ev = HAL_NET_EV(e->ctl.id), h = HAL_NET_HANDLE(e->ctl.id);
    if (ev == HAL_NET_EV_ACCEPT) {
        if (s_h >= 0 || !s_listening || !buffers()) {
            hal_net_close(h); /* one at a time */
            return true;
        }
        s_h = h;
        s_state = C_PLAIN;
        s_in_len = s_out_len = s_out_sent = 0;
        s_waiting = false;
        s_peer_name[0] = s_peer_id[0] = '\0';
        char who[48];
        LOG_I(TAG, "a computer connected (%s)", hal_net_peer(h, who, sizeof(who)) ? who : "?");
        post(LINKNET_EV_STATE, s_listening);
        return true;
    }
    if (h != s_h || s_h < 0) {
        return false;
    }
    if (ev == HAL_NET_EV_DATA) {
        read_more();
    } else if (ev == HAL_NET_EV_SENT) {
        flush();
    } else if (ev == HAL_NET_EV_CLOSED) {
        drop();
    }
    return true;
}
