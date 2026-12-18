/*
 * appnet.h — the network for card apps (pda.h revision 29, docs/network.md): web
 * requests on os/http.c and connections on hal_net_*, their events turned into
 * EVT_APPNET for the app, each app's cookies (os/cookie.c, kept in its data folder), the
 * user's answer to "Let ... use the network?" (/flash/netperm.txt) and the certificates
 * trusted on first use (/flash/tofu.txt). The pda_http_* and pda_net_* functions are
 * here too.
 *
 * Everything belongs to the running app and lives on the app heap (pda_malloc); it is all
 * closed when the app stops (appnet_app_stopped from pda_rt_end).
 */
#ifndef PDA_OS_APPNET_H
#define PDA_OS_APPNET_H

#include <stdbool.h>
#include <stdint.h>

#include "os/evt.h"

#define APPNET_PERM_FILE "/flash/netperm.txt"
#define APPNET_TOFU_FILE "/flash/tofu.txt"
#define APPNET_TOFU_MAX  128 /* hosts remembered; the oldest goes first */
#define APPNET_COOKIES   ".cookies"

/* EVT_NET of the app's connections (os_sys_handle): true if it was one of them. */
bool appnet_handle(const evt_t *e);
/* Starts requests that waited for a connection; timeouts. */
void appnet_tick(void);
/* Web requests card apps started since the start (the simulator's battery estimate). */
unsigned appnet_requests(void);
int32_t appnet_wait_ms(void); /* -1: nothing to wait for */
/* Whether an EVT_APPNET still belongs to the running app (pda_rt_translate). */
bool appnet_live(uint16_t id);
/* A finished request's answer headers, "name: value\n" each ("" if none; Lua's table). */
const char *appnet_answer_headers(int id);
/* The app stopped: closes everything and saves its cookies. */
void appnet_app_stopped(void);

/* A small "key value" file, a line each (the answers below, trusted certificates, and
 * os/pda_records.c's): the value of `key` into out, or false. */
bool appnet_kv_get(const char *path, const char *key, char *out, int cap);
/* Sets (value != NULL) or removes `key`; the newest line last, at most `max` lines. */
void appnet_kv_put(const char *path, const char *key, const char *value, int max);

/* The user's answer for app `id`: 1 allowed, 0 refused, -1 never asked. */
int appnet_perm(const char *id);
/* Keeps an answer (1 or 0), or forgets it (-1: asked again next time). */
void appnet_set_perm(const char *id, int allowed);

/* Trust on first use: 0 if `hash` is the certificate kept for host:port, or none was
 * (then it is kept), or `trusted` (from a trusted authority: kept in place of the old
 * one); PDA_NET_E_CERT_CHANGED otherwise. */
int appnet_tofu_check(const char *host, uint16_t port, const uint8_t hash[32], bool trusted);
/* Forgets host:port's certificate: 0, or PDA_E_NOENT. */
int appnet_tofu_forget(const char *host, uint16_t port);

/* The pure part of checking an app's request headers (tests): "Name: value" lines
 * separated by '\n' or "\r\n" -> each ending "\r\n" in out. Returns the length, or -1 for
 * a malformed line, a header the system sends itself, or too long. */
int appnet_headers(const char *in, char *out, int cap);

#endif
