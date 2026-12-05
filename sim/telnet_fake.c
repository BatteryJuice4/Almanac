/*
 * telnet_fake.c — a Telnet server in the simulator (docs/terminal.md) at bbs.test, port
 * 23, so the Terminal's Telnet can be tested without a network: a small bulletin board
 * that negotiates like a real server (DO TTYPE, DO NAWS, WILL ECHO, WILL SGA), asks for a
 * name and a password, and answers a few commands. Runs on the caller's thread through
 * net_sim.c, like the fake mail server.
 */
#include <stdio.h>
#include <string.h>

#include "sim.h"
#include "telnet_fake.h"

enum { ST_TTYPE, ST_LOGIN, ST_PASS, ST_MENU };

static int s_h = -1;
static int s_state;
static char s_line[64];
static int s_n;
static char s_user[32], s_ttype[16];
static int s_cols, s_rows;
/* negotiation parsing */
static int s_iac; /* 0 data, 1 after IAC, 2 after verb, 3 in SB, 4 SB after IAC */
static uint8_t s_sb[32];
static int s_sb_n;

static void out(const char *s, int n)
{
    net_sim_deliver(s_h, s, n < 0 ? (int)strlen(s) : n);
}

bool telnet_fake_match(const char *host, uint16_t port)
{
    return !strcmp(host, "bbs.test") && port == 23;
}

int telnet_fake_connect(int h)
{
    s_h = h;
    s_state = ST_TTYPE;
    s_n = s_iac = s_sb_n = 0;
    s_user[0] = s_ttype[0] = 0;
    s_cols = s_rows = 0;
    static const uint8_t hello[] = {255, 253, 24, 255, 253, 31, 255, 251, 1, 255, 251, 3};
    out((const char *)hello, sizeof(hello));
    static const uint8_t ask[] = {255, 250, 24, 1, 255, 240}; /* TTYPE SEND */
    out((const char *)ask, sizeof(ask));
    return 0;
}

static void prompt(void)
{
    out(s_state == ST_LOGIN ? "login: " : s_state == ST_PASS ? "Password: " : "bbs> ", -1);
}

static void welcome(void)
{
    char b[160];
    out("\r\n\033[1mWelcome to the Test BBS\033[0m (simulated)\r\n", -1);
    snprintf(b, sizeof(b), "Your terminal: %s, %dx%d\r\n\r\n", s_ttype[0] ? s_ttype : "?",
             s_cols, s_rows);
    out(b, -1);
    s_state = ST_LOGIN;
    prompt();
}

static void line(void)
{
    s_line[s_n] = 0;
    out("\r\n", 2);
    char b[160];
    if (s_state == ST_LOGIN) {
        snprintf(s_user, sizeof(s_user), "%.31s", s_line);
        s_state = ST_PASS;
    } else if (s_state == ST_PASS) {
        snprintf(b, sizeof(b), "Hello, %s. Commands: who, colors, quit\r\n", s_user);
        out(b, -1);
        s_state = ST_MENU;
    } else if (!strcmp(s_line, "who")) {
        snprintf(b, sizeof(b), "On now: %s, sysop\r\n", s_user);
        out(b, -1);
    } else if (!strcmp(s_line, "colors")) {
        out("\033[31mred \033[32mgreen \033[34mblue \033[7mreversed\033[0m\r\n", -1);
    } else if (!strcmp(s_line, "quit")) {
        out("Goodbye.\r\n", -1);
        net_sim_closed(s_h, 0);
        return;
    } else if (s_n) {
        snprintf(b, sizeof(b), "Unknown command: %s\r\n", s_line);
        out(b, -1);
    }
    s_n = 0;
    prompt();
}

static void subneg(void)
{
    if (s_sb_n >= 2 && s_sb[0] == 24 && s_sb[1] == 0) { /* TTYPE IS */
        int l = s_sb_n - 2 < (int)sizeof(s_ttype) - 1 ? s_sb_n - 2 : (int)sizeof(s_ttype) - 1;
        memcpy(s_ttype, s_sb + 2, (size_t)l);
        s_ttype[l] = 0;
        if (s_state == ST_TTYPE)
            welcome();
    } else if (s_sb_n >= 5 && s_sb[0] == 31) { /* NAWS */
        s_cols = s_sb[1] << 8 | s_sb[2];
        s_rows = s_sb[3] << 8 | s_sb[4];
    }
}

void telnet_fake_recv(int h, const void *data, int len)
{
    if (h != s_h)
        return;
    const uint8_t *p = data;
    for (int i = 0; i < len; i++) {
        uint8_t c = p[i];
        switch (s_iac) {
        case 0:
            if (c == 255) {
                s_iac = 1;
            } else if (c == '\r' || c == '\n') {
                if (c == '\r')
                    line();
            } else if (c == 0) {
                /* CR NUL */
            } else if (c == 0x7F || c == 8) {
                if (s_n > 0) {
                    s_n--;
                    if (s_state != ST_PASS)
                        out("\b \b", 3);
                }
            } else if (s_state != ST_TTYPE && s_n < (int)sizeof(s_line) - 1) {
                s_line[s_n++] = (char)c;
                if (s_state != ST_PASS) /* we said WILL ECHO */
                    out((const char *)&c, 1);
            }
            break;
        case 1:
            s_iac = c == 250 ? 3 : c >= 251 && c <= 254 ? 2 : 0;
            s_sb_n = 0;
            break;
        case 2: s_iac = 0; break; /* the answers to our offers: nothing to do */
        case 3:
            if (c == 255)
                s_iac = 4;
            else if (s_sb_n < (int)sizeof(s_sb))
                s_sb[s_sb_n++] = c;
            break;
        case 4:
            if (c == 240) {
                subneg();
                s_iac = 0;
            } else {
                if (s_sb_n < (int)sizeof(s_sb))
                    s_sb[s_sb_n++] = c;
                s_iac = 3;
            }
            break;
        default: s_iac = 0; break;
        }
    }
}

void telnet_fake_disconnect(int h)
{
    if (h == s_h)
        s_h = -1;
}
