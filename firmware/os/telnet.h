/*
 * telnet.h — the Telnet protocol for the Terminal (RFC 854; docs/terminal.md): option
 * negotiation in, data out, and escaping on the way to the server. No network code: the
 * caller moves the bytes (tests/unit/test_telnet.c).
 *
 * Options accepted: the server's ECHO and SUPPRESS-GO-AHEAD, our TERMINAL-TYPE (RFC 1091)
 * and NAWS (window size, RFC 1073). Everything else is refused.
 */
#ifndef PDA_OS_TELNET_H
#define PDA_OS_TELNET_H

#include <stdbool.h>
#include <stdint.h>

enum {
    TELNET_IAC = 255,
    TELNET_DONT = 254,
    TELNET_DO = 253,
    TELNET_WONT = 252,
    TELNET_WILL = 251,
    TELNET_SB = 250,
    TELNET_SE = 240,
    TELNET_OPT_ECHO = 1,
    TELNET_OPT_SGA = 3,
    TELNET_OPT_TTYPE = 24,
    TELNET_OPT_NAWS = 31,
};

typedef struct {
    uint8_t state, verb;
    uint8_t sb[32];
    int sb_n;
    bool remote_echo; /* the server echoes what we type (else the terminal shows it) */
    bool sga;         /* the server suppresses go-ahead */
    bool naws, ttype; /* we agreed to send the window size / terminal type */
    int cols, rows;
    char term[16];
    void (*send)(void *ctx, const void *data, int n); /* negotiation replies */
    void *ctx;
} telnet_t;

/* Sets up a session and sends our opening offers (DO SGA, WILL TTYPE, WILL NAWS). */
void telnet_init(telnet_t *t, const char *term, int cols, int rows,
                 void (*send)(void *ctx, const void *data, int n), void *ctx);
/* Bytes from the server: commands are handled (replies through send); the data bytes are
 * copied to out (at most n). Returns their count. */
int telnet_rx(telnet_t *t, const uint8_t *in, int n, uint8_t *out);
/* Bytes for the server from the keyboard: 0xFF doubled, a lone CR followed by NUL, the
 * Enter key ("\r" alone) sent as CR LF. out needs 2 * n bytes. Returns the length. */
int telnet_tx(const uint8_t *in, int n, uint8_t *out);
/* The window changed: sends the new size if the server asked for it. */
void telnet_resize(telnet_t *t, int cols, int rows);

#endif
