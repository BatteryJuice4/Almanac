/*
 * linkpc_fake.c — the fake computer (linkpc_fake.h). Replies come as the OS runs, so a script
 * waits after each command: "desktop pair", "wait 50", then checks the screen.
 */
#include "linkpc_fake.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hal.h"
#include "net_sim.h"
#include "os/link.h"
#include "os/linknet.h"
#include "os/linksec.h"

enum {
    P_NONE,      /* not connected */
    P_OPEN,      /* connected, nothing asked */
    P_PAIR,      /* "pair" sent */
    P_NONCE,     /* "pair-nonce" sent */
    P_CODE,      /* both codes known */
    P_DONE_SENT, /* "pair-done" sent, waiting for the device's user */
    P_PAIRED,    /* paired on this connection */
    P_REFUSED,   /* the device said no */
    P_SESSION_SENT,
    P_SESSION,   /* sealed */
    P_GONE,      /* the device closed it */
};

static int s_h = -1, s_state;
static uint8_t s_in[LINKNET_MAX + 64];
static int s_in_len;
static char s_last[LINKNET_MAX + 1]; /* the last reply, as text */
static linksec_pair_t s_pair;
static linksec_session_t s_sess;
static uint8_t s_key[LINKSEC_KEY], s_nonce[LINKSEC_NONCE];
static bool s_have_key;
static char s_id[2 * LINKSEC_ID + 1] = "a1b2c3d4e5f60718";
static uint8_t s_seed = 1;

static void fake_random(uint8_t *out, int n)
{
    for (int i = 0; i < n; i++) {
        out[i] = (uint8_t)(s_seed * 97 + i * 13 + (i * i * 7) % 251);
    }
    s_seed++;
}

static void send_frame(const char *text, int len)
{
    static uint8_t f[LINKNET_MAX + 64];
    int n = s_state == P_SESSION ? linksec_seal(&s_sess, (const uint8_t *)text, len, f + 4)
                                 : (memcpy(f + 4, text, (size_t)len), len);
    f[0] = (uint8_t)n;
    f[1] = (uint8_t)(n >> 8);
    f[2] = (uint8_t)(n >> 16);
    f[3] = (uint8_t)(n >> 24);
    net_sim_deliver(s_h, f, n + 4);
}

static bool hdr(const char *key, char *out, int cap)
{
    return link_header((const uint8_t *)s_last, (int)strlen(s_last), key, out, cap);
}

static bool ok_reply(void)
{
    return strstr(s_last, "\nstatus: ok\n") != NULL;
}

/* A whole reply arrived (s_last): the next step of pairing, or kept for "got". */
static void on_reply(void)
{
    char v[80];
    uint8_t b[LINKSEC_KEY];
    if (s_state == P_PAIR) {
        if (!ok_reply() || !hdr("key", v, sizeof(v)) || !linksec_unhex(v, b, LINKSEC_KEY) ||
            !linksec_pair_peer(&s_pair, b) || !hdr("commit", v, sizeof(v)) ||
            !linksec_unhex(v, b, 32)) {
            s_state = P_REFUSED;
            return;
        }
        linksec_pair_commit(&s_pair, b);
        char n[2 * LINKSEC_NONCE + 1], m[160];
        linksec_hex(s_pair.nonce, LINKSEC_NONCE, n);
        int len = snprintf(m, sizeof(m), "PDA-LINK 1\nop: pair-nonce\nnonce: %s\n\n", n);
        s_state = P_NONCE;
        send_frame(m, len);
    } else if (s_state == P_NONCE) {
        if (!ok_reply() || !hdr("nonce", v, sizeof(v)) || !linksec_unhex(v, b, LINKSEC_NONCE) ||
            !linksec_pair_nonce(&s_pair, b)) {
            s_state = P_REFUSED;
            return;
        }
        s_state = P_CODE;
    } else if (s_state == P_DONE_SENT) {
        if (ok_reply()) {
            linksec_pair_key(&s_pair, s_key);
            s_have_key = true;
            s_state = P_PAIRED;
        } else {
            s_state = P_REFUSED;
        }
        linksec_pair_end(&s_pair);
    } else if (s_state == P_SESSION_SENT) {
        if (ok_reply() && hdr("nonce", v, sizeof(v)) && linksec_unhex(v, b, LINKSEC_NONCE)) {
            linksec_session(&s_sess, s_key, s_nonce, b, false);
            s_state = P_SESSION;
        } else {
            s_state = P_REFUSED;
        }
    }
}

void linkpc_fake_recv(int h, const void *data, int len)
{
    if (h != s_h || s_in_len + len > (int)sizeof(s_in)) {
        return;
    }
    memcpy(s_in + s_in_len, data, (size_t)len);
    s_in_len += len;
    while (s_in_len >= 4) {
        int n = (int)(s_in[0] | s_in[1] << 8 | s_in[2] << 16 | (uint32_t)s_in[3] << 24);
        if (s_in_len < n + 4) {
            break;
        }
        int m = n;
        if (s_state == P_SESSION) {
            m = linksec_open(&s_sess, s_in + 4, n, (uint8_t *)s_last);
            if (m < 0) {
                snprintf(s_last, sizeof(s_last), "(a reply that does not open)");
                m = (int)strlen(s_last);
            }
        } else {
            memcpy(s_last, s_in + 4, (size_t)(n < LINKNET_MAX ? n : LINKNET_MAX));
            m = n < LINKNET_MAX ? n : LINKNET_MAX;
        }
        s_last[m] = '\0';
        memmove(s_in, s_in + 4 + n, (size_t)(s_in_len - 4 - n));
        s_in_len -= 4 + n;
        on_reply();
    }
}

void linkpc_fake_disconnect(int h)
{
    if (h == s_h) {
        s_h = -1;
        s_state = P_GONE;
        s_in_len = 0;
    }
}

static const char *const k_states[] = {"none",   "open",    "pair",    "nonce",
                                       "code",   "waiting", "paired",  "refused",
                                       "asking", "session", "gone"};

/* Words joined with spaces; \n = newline, \s = a space. */
static int join(int argc, char **argv, char *out, int cap)
{
    int n = 0;
    for (int i = 0; i < argc && n < cap - 1; i++) {
        if (i) {
            out[n++] = ' ';
        }
        for (const char *c = argv[i]; *c && n < cap - 1; c++) {
            if (*c == '\\' && c[1]) {
                c++;
                out[n++] = *c == 'n' ? '\n' : *c == 's' ? ' ' : *c;
            } else {
                out[n++] = *c;
            }
        }
    }
    out[n] = '\0';
    return n;
}

bool linkpc_fake_command(int argc, char **argv, const char **why)
{
    static char msg[LINKNET_MAX];
    const char *sub = argv[0];
    if (!strcmp(sub, "connect") && argc == 1) {
        int h = net_sim_accept_fake();
        if (h < 0) {
            *why = "desktop connect: the device is not listening";
            return false;
        }
        s_h = h;
        s_state = P_OPEN;
        s_in_len = 0;
        s_last[0] = '\0';
        return true;
    }
    if (!strcmp(sub, "is") && argc == 2) {
        if (strcmp(argv[1], k_states[s_state]) != 0) {
            static char w[80];
            snprintf(w, sizeof(w), "desktop is: the fake computer is %s", k_states[s_state]);
            *why = w;
            return false;
        }
        return true;
    }
    if (!strcmp(sub, "new-id") && argc == 1) { /* another computer, never paired */
        snprintf(s_id, sizeof(s_id), "0f1e2d3c4b5a6978");
        s_have_key = false;
        return true;
    }
    if (s_h < 0) {
        *why = "desktop: not connected (desktop connect)";
        return false;
    }
    if (!strcmp(sub, "pair")) {
        char name[LINKNET_NAME] = "Test PC";
        if (argc > 1) {
            join(argc - 1, argv + 1, name, sizeof(name));
        }
        uint8_t r[LINKSEC_RANDOM];
        fake_random(r, sizeof(r));
        linksec_pair_begin(&s_pair, false, r);
        char key[2 * LINKSEC_KEY + 1];
        linksec_hex(s_pair.pub, LINKSEC_KEY, key);
        int len = snprintf(msg, sizeof(msg),
                           "PDA-LINK 1\nop: pair\nclient: %s\nclient-id: %s\nkey: %s\n\n", name,
                           s_id, key);
        s_state = P_PAIR;
        send_frame(msg, len);
        return true;
    }
    if (!strcmp(sub, "code") && argc == 2 && !strcmp(argv[1], "same")) {
        uint32_t dev;
        char name[LINKNET_NAME];
        if (s_state != P_CODE || !linknet_pairing_code(&dev, name, sizeof(name))) {
            *why = "desktop code same: no code on both sides yet";
            return false;
        }
        if (dev != linksec_pair_code(&s_pair)) {
            *why = "desktop code same: the codes differ";
            return false;
        }
        return true;
    }
    if (!strcmp(sub, "confirm") && argc == 1) {
        if (s_state != P_CODE) {
            *why = "desktop confirm: no code to confirm";
            return false;
        }
        s_state = P_DONE_SENT;
        int len = snprintf(msg, sizeof(msg), "PDA-LINK 1\nop: pair-done\n\n");
        send_frame(msg, len);
        return true;
    }
    if (!strcmp(sub, "session") && argc == 1) {
        if (!s_have_key) { /* asks anyway: the device should say not-paired */
            memset(s_key, 0, sizeof(s_key));
        }
        fake_random(s_nonce, LINKSEC_NONCE);
        char n[2 * LINKSEC_NONCE + 1];
        linksec_hex(s_nonce, LINKSEC_NONCE, n);
        int len = snprintf(msg, sizeof(msg),
                           "PDA-LINK 1\nop: session\nclient-id: %s\nnonce: %s\n\n", s_id, n);
        s_state = P_SESSION_SENT;
        send_frame(msg, len);
        return true;
    }
    if (!strcmp(sub, "send") && argc >= 2) {
        /* desktop send OP [key=value]... [body WORDS...] */
        int n = snprintf(msg, sizeof(msg), "PDA-LINK 1\nop: %s\n", argv[1]);
        int i = 2;
        for (; i < argc && strcmp(argv[i], "body") != 0; i++) {
            char *eq = strchr(argv[i], '=');
            if (!eq) {
                *why = "desktop send: key=value expected";
                return false;
            }
            char v[256];
            char *one[1] = {eq + 1};
            join(1, one, v, sizeof(v));
            n += snprintf(msg + n, sizeof(msg) - (size_t)n, "%.*s: %s\n", (int)(eq - argv[i]),
                          argv[i], v);
        }
        static char body[LINKNET_MAX / 2];
        int bl = i < argc ? join(argc - i - 1, argv + i + 1, body, sizeof(body)) : 0;
        if (bl) {
            n += snprintf(msg + n, sizeof(msg) - (size_t)n, "length: %d\n", bl);
        }
        n += snprintf(msg + n, sizeof(msg) - (size_t)n, "\n");
        memcpy(msg + n, body, (size_t)bl);
        s_last[0] = '\0';
        send_frame(msg, n + bl);
        return true;
    }
    if (!strcmp(sub, "got") && argc >= 2) {
        char want[256];
        join(argc - 1, argv + 1, want, sizeof(want));
        if (!strstr(s_last, want)) {
            static char w[700];
            snprintf(w, sizeof(w), "desktop got: no \"%s\" in: %.300s", want, s_last);
            *why = w;
            return false;
        }
        return true;
    }
    if (!strcmp(sub, "close") && argc == 1) {
        net_sim_closed(s_h, 0);
        s_h = -1;
        s_state = P_NONE;
        return true;
    }
    *why = "desktop: unknown command";
    return false;
}
