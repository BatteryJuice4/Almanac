/*
 * telnet.c — the Telnet protocol (telnet.h).
 *
 * Replies are sent only when an option's state changes (RFC 854's rule against loops):
 * for the options we refuse, a request to turn them on gets one refusal and a request to
 * turn them off gets nothing.
 */
#include "os/telnet.h"

#include <stdio.h>
#include <string.h>

enum { S_DATA, S_IAC, S_OPT, S_SB, S_SB_IAC, S_CR };

static void send3(telnet_t *t, uint8_t verb, uint8_t opt)
{
    uint8_t b[3] = {TELNET_IAC, verb, opt};
    t->send(t->ctx, b, 3);
}

static void send_naws(telnet_t *t)
{
    uint8_t b[16];
    int n = 0;
    b[n++] = TELNET_IAC;
    b[n++] = TELNET_SB;
    b[n++] = TELNET_OPT_NAWS;
    uint8_t v[4] = {(uint8_t)(t->cols >> 8), (uint8_t)t->cols, (uint8_t)(t->rows >> 8),
                    (uint8_t)t->rows};
    for (int i = 0; i < 4; i++) {
        b[n++] = v[i];
        if (v[i] == TELNET_IAC)
            b[n++] = TELNET_IAC;
    }
    b[n++] = TELNET_IAC;
    b[n++] = TELNET_SE;
    t->send(t->ctx, b, n);
}

void telnet_init(telnet_t *t, const char *term, int cols, int rows,
                 void (*send)(void *ctx, const void *data, int n), void *ctx)
{
    memset(t, 0, sizeof(*t));
    snprintf(t->term, sizeof(t->term), "%s", term);
    t->cols = cols;
    t->rows = rows;
    t->send = send;
    t->ctx = ctx;
    /* our offers; the server's answers are then acknowledgements, not new requests */
    t->ttype = t->naws = true;
    send3(t, TELNET_DO, TELNET_OPT_SGA);
    send3(t, TELNET_WILL, TELNET_OPT_TTYPE);
    send3(t, TELNET_WILL, TELNET_OPT_NAWS);
    t->sga = true; /* asked for; a WONT turns it off */
}

static void option(telnet_t *t, uint8_t verb, uint8_t opt)
{
    switch (verb) {
    case TELNET_WILL: /* the server offers to do something */
        if (opt == TELNET_OPT_ECHO || opt == TELNET_OPT_SGA) {
            bool *on = opt == TELNET_OPT_ECHO ? &t->remote_echo : &t->sga;
            if (!*on || opt == TELNET_OPT_ECHO) {
                if (!*on)
                    send3(t, TELNET_DO, opt);
                *on = true;
            }
        } else {
            send3(t, TELNET_DONT, opt);
        }
        break;
    case TELNET_WONT:
        if (opt == TELNET_OPT_ECHO && t->remote_echo) {
            t->remote_echo = false;
            send3(t, TELNET_DONT, opt);
        } else if (opt == TELNET_OPT_SGA && t->sga) {
            t->sga = false;
            send3(t, TELNET_DONT, opt);
        }
        break;
    case TELNET_DO: /* the server asks us to do something */
        if (opt == TELNET_OPT_NAWS) {
            if (!t->naws)
                send3(t, TELNET_WILL, opt);
            t->naws = true;
            send_naws(t);
        } else if (opt == TELNET_OPT_TTYPE) {
            if (!t->ttype)
                send3(t, TELNET_WILL, opt);
            t->ttype = true;
        } else if (opt == TELNET_OPT_SGA) {
            send3(t, TELNET_WILL, opt); /* we never send go-aheads anyway */
        } else {
            send3(t, TELNET_WONT, opt);
        }
        break;
    case TELNET_DONT:
        if (opt == TELNET_OPT_NAWS && t->naws) {
            t->naws = false;
            send3(t, TELNET_WONT, opt);
        } else if (opt == TELNET_OPT_TTYPE && t->ttype) {
            t->ttype = false;
            send3(t, TELNET_WONT, opt);
        }
        break;
    default: break;
    }
}

static void subneg(telnet_t *t)
{
    /* TERMINAL-TYPE SEND (1): answer IS (0) and the name */
    if (t->sb_n >= 2 && t->sb[0] == TELNET_OPT_TTYPE && t->sb[1] == 1 && t->ttype) {
        uint8_t b[32];
        int n = 0, l = (int)strlen(t->term);
        b[n++] = TELNET_IAC;
        b[n++] = TELNET_SB;
        b[n++] = TELNET_OPT_TTYPE;
        b[n++] = 0;
        memcpy(b + n, t->term, (size_t)l);
        n += l;
        b[n++] = TELNET_IAC;
        b[n++] = TELNET_SE;
        t->send(t->ctx, b, n);
    }
}

int telnet_rx(telnet_t *t, const uint8_t *in, int n, uint8_t *out)
{
    int k = 0;
    for (int i = 0; i < n; i++) {
        uint8_t c = in[i];
        switch (t->state) {
        case S_DATA:
            if (c == TELNET_IAC)
                t->state = S_IAC;
            else if (c == '\r') {
                out[k++] = c;
                t->state = S_CR;
            } else
                out[k++] = c;
            break;
        case S_CR: /* CR NUL is a bare CR */
            t->state = S_DATA;
            if (c == 0)
                break;
            i--; /* look at it again as data */
            break;
        case S_IAC:
            if (c == TELNET_IAC) {
                out[k++] = c;
                t->state = S_DATA;
            } else if (c >= TELNET_WILL && c <= TELNET_DONT) {
                t->verb = c;
                t->state = S_OPT;
            } else if (c == TELNET_SB) {
                t->sb_n = 0;
                t->state = S_SB;
            } else {
                t->state = S_DATA; /* NOP, GA, AYT ...: nothing to do */
            }
            break;
        case S_OPT:
            option(t, t->verb, c);
            t->state = S_DATA;
            break;
        case S_SB:
            if (c == TELNET_IAC)
                t->state = S_SB_IAC;
            else if (t->sb_n < (int)sizeof(t->sb))
                t->sb[t->sb_n++] = c;
            break;
        case S_SB_IAC:
            if (c == TELNET_SE) {
                subneg(t);
                t->state = S_DATA;
            } else {
                if (c == TELNET_IAC && t->sb_n < (int)sizeof(t->sb))
                    t->sb[t->sb_n++] = c;
                t->state = S_SB;
            }
            break;
        default: t->state = S_DATA; break;
        }
    }
    return k;
}

int telnet_tx(const uint8_t *in, int n, uint8_t *out)
{
    if (n == 1 && in[0] == '\r') { /* Enter */
        out[0] = '\r';
        out[1] = '\n';
        return 2;
    }
    int k = 0;
    for (int i = 0; i < n; i++) {
        out[k++] = in[i];
        if (in[i] == TELNET_IAC)
            out[k++] = TELNET_IAC;
        else if (in[i] == '\r' && (i + 1 >= n || in[i + 1] != '\n'))
            out[k++] = 0;
    }
    return k;
}

void telnet_resize(telnet_t *t, int cols, int rows)
{
    if (cols == t->cols && rows == t->rows)
        return;
    t->cols = cols;
    t->rows = rows;
    if (t->naws)
        send_naws(t);
}
