/*
 * irc_fake.c — an IRC server in the simulator at irc.test (irc_fake.h), enough of RFC 1459 /
 * 2812 to test a client: registration (NICK, USER, PASS ignored; "taken" is a nickname in use),
 * the welcome and a message of the day, JOIN with a topic and names, PART, PRIVMSG and NOTICE,
 * NICK, TOPIC, LIST, NAMES, WHOIS, PING/PONG, QUIT, and NickServ's IDENTIFY. Two people are
 * there: alice answers "hello" in a channel and says back what she is told privately; bob is
 * quiet. One connection at a time, run on the caller's thread through net_sim.c.
 *
 * Script commands:
 *   irc say NICK TARGET TEXT...  NICK says TEXT in TARGET (a channel, or the client's nick;
 *                                a channel's '#' may be left out, as a script's '#' is a comment)
 *   irc act NICK TARGET TEXT...  the same as an action ("/me")
 *   irc join NICK CHANNEL | irc part NICK CHANNEL | irc quit NICK
 *   irc ping                     the server pings: the client must PONG (see `irc asked`)
 *   irc asked TEXT...            a line the client sent since `irc reset` holds TEXT
 *   irc drop                     the server closes the connection
 *   irc reset                    forget what was sent
 */
#include "irc_fake.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "hal.h"
#include "os/sha256.h"

#define SRV      "irc.test"
#define CHANS    8
#define SENT_MAX 8192

typedef struct {
    char name[32];
    char topic[96];
    bool alice, bob; /* who else is there */
} chan_t;

static int s_h = -1;
static char s_line[512];
static int s_n;
static char s_nick[32];
static bool s_user, s_welcomed;
static chan_t s_chan[CHANS];
static char s_sent[SENT_MAX]; /* what the client sent, line by line */
static int s_sent_n;

static void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *fmt, ...)
{
    if (s_h < 0) {
        return;
    }
    char b[600];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof(b) - 2, fmt, ap);
    va_end(ap);
    if (n < 0) {
        return;
    }
    if (n > (int)sizeof(b) - 3) {
        n = (int)sizeof(b) - 3;
    }
    b[n++] = '\r';
    b[n++] = '\n';
    net_sim_deliver(s_h, b, n);
}

bool irc_fake_match(const char *host, uint16_t port)
{
    (void)port;
    return !strcasecmp(host, SRV);
}

static void reset_chans(void)
{
    memset(s_chan, 0, sizeof(s_chan));
    snprintf(s_chan[0].name, sizeof(s_chan[0].name), "#almanac");
    snprintf(s_chan[0].topic, sizeof(s_chan[0].topic), "Almanac users: questions welcome");
    s_chan[0].alice = s_chan[0].bob = true;
    snprintf(s_chan[1].name, sizeof(s_chan[1].name), "#help");
    snprintf(s_chan[1].topic, sizeof(s_chan[1].topic), "Ask, then wait a little");
    s_chan[1].bob = true;
}

int irc_fake_connect(int h, uint16_t port, unsigned flags, uint8_t cert[32], bool *trusted)
{
    bool tls = (flags & HAL_NET_TLS) != 0;
    if (!((port == 6667 && !tls) || (port == 6697 && tls))) {
        return HAL_NET_E_CONNECT;
    }
    if (tls) {
        static const char seed[] = "fake certificate irc.test";
        sha256_t s;
        sha256_init(&s);
        sha256_update(&s, seed, strlen(seed));
        sha256_final(&s, cert);
        *trusted = true;
    }
    s_h = h;
    s_n = 0;
    s_nick[0] = '\0';
    s_user = s_welcomed = false;
    reset_chans();
    out(":" SRV " NOTICE * :*** Looking up your hostname");
    return HAL_NET_OK;
}

void irc_fake_disconnect(int h)
{
    if (h == s_h) {
        s_h = -1;
    }
}

static chan_t *chan(const char *name, bool make)
{
    for (int i = 0; i < CHANS; i++) {
        if (s_chan[i].name[0] && !strcasecmp(s_chan[i].name, name)) {
            return &s_chan[i];
        }
    }
    if (!make) {
        return NULL;
    }
    for (int i = 0; i < CHANS; i++) {
        if (!s_chan[i].name[0]) {
            snprintf(s_chan[i].name, sizeof(s_chan[i].name), "%s", name);
            return &s_chan[i];
        }
    }
    return NULL;
}

static bool joined[CHANS];

static int chan_index(const chan_t *c)
{
    return (int)(c - s_chan);
}

static void names(const chan_t *c)
{
    out(":" SRV " 353 %s = %s :@%s%s%s", s_nick, c->name, s_nick, c->alice ? " alice" : "", c->bob ? " +bob" : "");
    out(":" SRV " 366 %s %s :End of /NAMES list.", s_nick, c->name);
}

static void welcome(void)
{
    s_welcomed = true;
    out(":" SRV " 001 %s :Welcome to the Test IRC Network %s", s_nick, s_nick);
    out(":" SRV " 002 %s :Your host is " SRV ", running a simulator", s_nick);
    out(":" SRV " 005 %s CHANTYPES=# PREFIX=(ov)@+ NICKLEN=30 NETWORK=TestNet :are supported by this server", s_nick);
    out(":" SRV " 375 %s :- " SRV " Message of the Day -", s_nick);
    out(":" SRV " 372 %s :- This network is a simulation. Be kind.", s_nick);
    out(":" SRV " 376 %s :End of /MOTD command.", s_nick);
}

/* Splits "CMD a b :trailing" into words (the trailing one keeps its spaces). */
static int split(char *l, char **w, int max)
{
    int n = 0;
    while (*l && n < max) {
        while (*l == ' ') {
            l++;
        }
        if (!*l) {
            break;
        }
        if (*l == ':') {
            w[n++] = l + 1;
            break;
        }
        w[n++] = l;
        while (*l && *l != ' ') {
            l++;
        }
        if (*l) {
            *l++ = '\0';
        }
    }
    return n;
}

static void privmsg(const char *target, const char *text)
{
    if (target[0] == '#') {
        chan_t *c = chan(target, false);
        if (!c || !joined[chan_index(c)]) {
            out(":" SRV " 404 %s %s :Cannot send to channel", s_nick, target);
            return;
        }
        if (c->alice && strcasestr(text, "hello")) {
            out(":alice!alice@users.test PRIVMSG %s :hi %s!", c->name, s_nick);
        }
        return;
    }
    if (!strcasecmp(target, "alice")) {
        out(":alice!alice@users.test PRIVMSG %s :You said: %s", s_nick, text);
    } else if (!strcasecmp(target, "NickServ")) {
        if (!strncasecmp(text, "IDENTIFY ", 9)) {
            bool ok = !strcmp(text + 9, "secret");
            out(":NickServ!services@" SRV " NOTICE %s :%s", s_nick,
                ok ? "You are now identified." : "Invalid password.");
        }
    } else if (strcasecmp(target, "bob") != 0) {
        out(":" SRV " 401 %s %s :No such nick/channel", s_nick, target);
    }
}

static void command(char *line)
{
    char *w[16];
    int n = split(line, w, 16);
    if (n == 0) {
        return;
    }
    const char *cmd = w[0];
    if (!strcasecmp(cmd, "PASS") || !strcasecmp(cmd, "CAP")) {
        return;
    }
    if (!strcasecmp(cmd, "NICK") && n >= 2) {
        if (!strcasecmp(w[1], "taken") || !strcasecmp(w[1], "alice") || !strcasecmp(w[1], "bob")) {
            out(":" SRV " 433 %s %s :Nickname is already in use.", s_nick[0] ? s_nick : "*", w[1]);
            return;
        }
        if (s_welcomed) {
            out(":%s!%s@pda.test NICK :%s", s_nick, s_nick, w[1]);
        }
        snprintf(s_nick, sizeof(s_nick), "%s", w[1]);
        if (!s_welcomed && s_user) {
            welcome();
        }
        return;
    }
    if (!strcasecmp(cmd, "USER")) {
        s_user = true;
        if (s_nick[0] && !s_welcomed) {
            welcome();
        }
        return;
    }
    if (!strcasecmp(cmd, "PING")) {
        out(":" SRV " PONG " SRV " :%s", n >= 2 ? w[1] : SRV);
        return;
    }
    if (!s_welcomed) {
        if (strcasecmp(cmd, "PONG") != 0 && strcasecmp(cmd, "QUIT") != 0) {
            out(":" SRV " 451 * :You have not registered");
        }
        if (strcasecmp(cmd, "QUIT") != 0) {
            return;
        }
    }
    if (!strcasecmp(cmd, "JOIN") && n >= 2) {
        char list[128];
        snprintf(list, sizeof(list), "%s", w[1]);
        for (char *name = strtok(list, ","); name; name = strtok(NULL, ",")) {
            if (name[0] != '#') {
                out(":" SRV " 403 %s %s :No such channel", s_nick, name);
                continue;
            }
            chan_t *c = chan(name, true);
            if (!c) {
                continue;
            }
            joined[chan_index(c)] = true;
            out(":%s!%s@pda.test JOIN %s", s_nick, s_nick, c->name);
            if (c->topic[0]) {
                out(":" SRV " 332 %s %s :%s", s_nick, c->name, c->topic);
            }
            names(c);
        }
    } else if (!strcasecmp(cmd, "PART") && n >= 2) {
        chan_t *c = chan(w[1], false);
        if (c && joined[chan_index(c)]) {
            joined[chan_index(c)] = false;
            out(":%s!%s@pda.test PART %s%s%s", s_nick, s_nick, c->name, n >= 3 ? " :" : "", n >= 3 ? w[2] : "");
        } else {
            out(":" SRV " 442 %s %s :You're not on that channel", s_nick, w[1]);
        }
    } else if ((!strcasecmp(cmd, "PRIVMSG") || !strcasecmp(cmd, "NOTICE")) && n >= 3) {
        if (!strcasecmp(cmd, "PRIVMSG")) {
            privmsg(w[1], w[2]);
        }
    } else if (!strcasecmp(cmd, "TOPIC") && n >= 2) {
        chan_t *c = chan(w[1], false);
        if (!c) {
            out(":" SRV " 403 %s %s :No such channel", s_nick, w[1]);
        } else if (n >= 3) {
            snprintf(c->topic, sizeof(c->topic), "%s", w[2]);
            out(":%s!%s@pda.test TOPIC %s :%s", s_nick, s_nick, c->name, c->topic);
        } else if (c->topic[0]) {
            out(":" SRV " 332 %s %s :%s", s_nick, c->name, c->topic);
        } else {
            out(":" SRV " 331 %s %s :No topic is set", s_nick, c->name);
        }
    } else if (!strcasecmp(cmd, "NAMES") && n >= 2) {
        chan_t *c = chan(w[1], false);
        if (c) {
            names(c);
        }
    } else if (!strcasecmp(cmd, "LIST")) {
        out(":" SRV " 321 %s Channel :Users  Name", s_nick);
        for (int i = 0; i < CHANS; i++) {
            if (s_chan[i].name[0]) {
                int users = joined[i] + s_chan[i].alice + s_chan[i].bob;
                out(":" SRV " 322 %s %s %d :%s", s_nick, s_chan[i].name, users, s_chan[i].topic);
            }
        }
        out(":" SRV " 323 %s :End of /LIST", s_nick);
    } else if (!strcasecmp(cmd, "WHOIS") && n >= 2) {
        if (!strcasecmp(w[1], "alice") || !strcasecmp(w[1], "bob") || !strcasecmp(w[1], s_nick)) {
            out(":" SRV " 311 %s %s %s users.test * :%s", s_nick, w[1], w[1],
                !strcasecmp(w[1], "alice") ? "Alice Example" : !strcasecmp(w[1], "bob") ? "Bob Example" : "Almanac user");
            out(":" SRV " 318 %s %s :End of /WHOIS list.", s_nick, w[1]);
        } else {
            out(":" SRV " 401 %s %s :No such nick/channel", s_nick, w[1]);
        }
    } else if (!strcasecmp(cmd, "QUIT")) {
        out("ERROR :Closing Link: %s (%s)", s_nick[0] ? s_nick : "*", n >= 2 ? w[1] : "Client Quit");
        int h = s_h;
        s_h = -1;
        net_sim_closed(h, 0);
    } else if (strcasecmp(cmd, "PONG") != 0 && strcasecmp(cmd, "MODE") != 0) {
        out(":" SRV " 421 %s %s :Unknown command", s_nick, cmd);
    }
}

void irc_fake_recv(int h, const void *data, int len)
{
    if (h != s_h) {
        return;
    }
    const char *p = data;
    for (int i = 0; i < len && s_h >= 0; i++) {
        char ch = p[i];
        if (ch == '\r') {
            continue;
        }
        if (ch != '\n') {
            if (s_n < (int)sizeof(s_line) - 1) {
                s_line[s_n++] = ch;
            }
            continue;
        }
        s_line[s_n] = '\0';
        s_n = 0;
        int l = (int)strlen(s_line);
        if (s_sent_n + l + 2 < SENT_MAX) {
            memcpy(s_sent + s_sent_n, s_line, (size_t)l);
            s_sent_n += l;
            s_sent[s_sent_n++] = '\n';
            s_sent[s_sent_n] = '\0';
        }
        command(s_line);
    }
}

void irc_fake_reset(void)
{
    s_sent_n = 0;
    s_sent[0] = '\0';
    memset(joined, 0, sizeof(joined));
}

static void join_words(int argc, char **argv, int from, char *out_, size_t cap)
{
    out_[0] = '\0';
    for (int i = from; i < argc; i++) {
        if (i > from) {
            strncat(out_, " ", cap - strlen(out_) - 1);
        }
        strncat(out_, argv[i], cap - strlen(out_) - 1);
    }
}

bool irc_fake_command(int argc, char **argv, const char **why)
{
    static char msg[160];
    char text[400];
    if (!strcmp(argv[0], "reset") && argc == 1) {
        s_sent_n = 0;
        s_sent[0] = '\0';
        return true;
    }
    if (!strcmp(argv[0], "asked") && argc >= 2) {
        join_words(argc, argv, 1, text, sizeof(text));
        if (strstr(s_sent, text)) {
            return true;
        }
        snprintf(msg, sizeof(msg), "irc asked: no line held \"%.100s\"", text);
        *why = msg;
        return false;
    }
    if (s_h < 0) {
        *why = "irc: nothing is connected to irc.test";
        return false;
    }
    /* A target that is not the client's nick is a channel: the '#' may be left out (a script's
     * '#' starts a comment). */
    char target[40];
    if (argc >= 3) {
        bool chan_name = argv[2][0] == '#' || argv[2][0] == '&';
        bool person = !strcasecmp(argv[2], s_nick);
        snprintf(target, sizeof(target), "%s%s", chan_name || person ? "" : "#", argv[2]);
    }
    if ((!strcmp(argv[0], "say") || !strcmp(argv[0], "act")) && argc >= 4) {
        join_words(argc, argv, 3, text, sizeof(text));
        if (!strcmp(argv[0], "act")) {
            out(":%s!%s@users.test PRIVMSG %s :\x01" "ACTION %s\x01", argv[1], argv[1], target, text);
        } else {
            out(":%s!%s@users.test PRIVMSG %s :%s", argv[1], argv[1], target, text);
        }
        return true;
    }
    if ((!strcmp(argv[0], "join") || !strcmp(argv[0], "part")) && argc == 3) {
        chan_t *c = chan(target, false);
        if (c) {
            bool on = !strcmp(argv[0], "join");
            if (!strcasecmp(argv[1], "alice")) {
                c->alice = on;
            } else if (!strcasecmp(argv[1], "bob")) {
                c->bob = on;
            }
        }
        out(":%s!%s@users.test %s %s", argv[1], argv[1], !strcmp(argv[0], "join") ? "JOIN" : "PART", target);
        return true;
    }
    if (!strcmp(argv[0], "quit") && argc == 2) {
        for (int i = 0; i < CHANS; i++) {
            if (!strcasecmp(argv[1], "alice")) {
                s_chan[i].alice = false;
            } else if (!strcasecmp(argv[1], "bob")) {
                s_chan[i].bob = false;
            }
        }
        out(":%s!%s@users.test QUIT :Gone to lunch", argv[1], argv[1]);
        return true;
    }
    if (!strcmp(argv[0], "ping") && argc == 1) {
        out("PING :" SRV);
        return true;
    }
    if (!strcmp(argv[0], "drop") && argc == 1) {
        int h = s_h;
        s_h = -1;
        net_sim_closed(h, 0);
        return true;
    }
    *why = "irc: say|act NICK TARGET TEXT, join|part NICK CHANNEL, quit NICK, ping, asked TEXT, drop or reset";
    return false;
}
