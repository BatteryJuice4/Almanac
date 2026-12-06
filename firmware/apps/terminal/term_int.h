/*
 * term_int.h — what the Terminal's parts share: the screen (term.c), the saved hosts and
 * their forms (term_hosts.c), remote connections (term_net.c).
 */
#ifndef PDA_TERM_INT_H
#define PDA_TERM_INT_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"
#include "ui/form.h"

/* ---- term.c ---- */
void term_show(ui_form_t *f);     /* puts a form on screen */
void term_show_main(void);        /* back to the terminal */
void term_put(const void *d, int n); /* received bytes to the emulator */
void term_say(const char *s);     /* a note on a line of its own */
void term_flush(void);            /* redraw what changed */
int term_cols(void);
int term_rows(void);
void term_remote_title(const char *name); /* the title bar's connection name */

/* ---- term_hosts.c: saved hosts in /flash/term.json ---- */
#define TH_MAX 16
enum { TH_TELNET, TH_SSH };
typedef struct {
    char name[24];
    uint8_t type;   /* TH_* */
    char host[64];  /* HAL_NET_HOST_MAX */
    uint16_t port;
    char user[32];  /* SSH */
    char key[24];   /* SSH: an imported key's name, "" = password */
} term_host_t;

void thosts_start(void); /* app start: its memory from the app heap */
void thosts_load(void);
int thosts_save(void);
int thosts_count(void);
term_host_t *thosts_get(int i);
bool thosts_flag(const char *name);         /* "telnet_warned" ... */
void thosts_set_flag(const char *name, bool on);
/* The Hosts list form and the host editor. */
void thosts_open(void);
bool thosts_showing(void);
void thosts_handle(const evt_t *e);

/* ---- term_net.c: a Telnet or SSH session ---- */
void tnet_start(void); /* app start: its memory from the app heap */
void tnet_connect(const term_host_t *h);
bool tnet_active(void);              /* connecting or connected */
void tnet_send(const char *s, int n); /* bytes from the keys */
void tnet_event(const evt_t *e);     /* EVT_NET */
void tnet_resize(int cols, int rows);
void tnet_tick(void); /* EVT_NIL: the app's timer (SSH keepalives) */
void tnet_close(void);
void tnet_reply(const char *s, int n); /* the emulator's answers (DSR, DA) */
void tnet_end(const char *why);        /* the session is over: closes, says why */

/* ---- term_ssh.c: the SSH part of a session (libssh2) ---- */
bool tssh_available(void);           /* false in a build without libssh2 */
void tssh_start(void);               /* app start */
int tssh_begin(int h, const term_host_t *host); /* the connection opened */
void tssh_pump(void);                /* EVT_NET: one more step */
void tssh_send(const char *s, int n);
void tssh_resize(int cols, int rows);
void tssh_tick(void);
void tssh_end(void);                 /* frees the session (the caller closes) */
/* A new ECDSA P-256 key: the private key as PEM, the public one as OpenSSH's line. */
int tssh_keygen(const char *comment, char *priv, int priv_cap, char *pub, int pub_cap);

/* ---- term_keys.c: SSH keys in /flash/ssh/keys ---- */
#define TK_MAX 8
int tkeys_list(char names[][24], int max); /* the keys' names, sorted */
void tkeys_start(void);                    /* app start */
void tkeys_open(void);                     /* the SSH Keys form */
bool tkeys_showing(void);
void tkeys_handle(const evt_t *e);

#endif
