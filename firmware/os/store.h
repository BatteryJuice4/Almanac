/*
 * store.h — the app store's service (docs/store.md) under the Store app (apps/store):
 * the sources the user trusts, which source each installed app came from, and downloads.
 *
 * The sources are saved in /flash/store.json:
 *   {"sources": [{"name": "...", "url": "https://.../", "key": "<64 hex>"}], "origins": {}}
 * and where each installed app came from on the card, beside the apps, in
 * PDA/apps/.origins.json (written by Almanac Desktop too, 2026-12-10):
 *   {"origins": {"<app id>": "<source url>"}}
 * (Before that, the origins were in /flash/store.json: still read from there while the
 * card has no file.)
 * A source's key is pinned when it is added (the user compares its fingerprint); an index
 * that its key didn't sign is refused. Updates come only from an app's own source.
 */
#ifndef PDA_OS_STORE_H
#define PDA_OS_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "os/evt.h"
#include "os/http.h"
#include "os/sha256.h"
#include "os/store_idx.h"

#define STORE_SOURCES_MAX 8
#define STORE_URL_MAX     160
#define STORE_ORIGINS_MAX 128
#define STORE_CACHE_DIR   "/sd/PDA/.cache/store"

/* The calls below about sources and origins work between store_begin and store_end: the
 * caller lends store_work_size() bytes (the Store app, from its heap). Otherwise they
 * find nothing and save nothing. */
size_t store_work_size(void);
void store_begin(void *work);
void store_end(void);

typedef struct {
    char name[40];
    char url[STORE_URL_MAX]; /* ends with '/' */
    uint8_t key[STORE_KEY_BYTES];
} store_source_t;

/* The saved sources (up to STORE_SOURCES_MAX); returns how many. */
int store_sources(store_source_t *out, int cap);
/* Adds one, or replaces the one with the same URL. False if there is no room or it can't
 * be saved. */
bool store_source_add(const store_source_t *s);
/* Removes the one with this URL (its apps stay installed, with no source to update from). */
bool store_source_remove(const char *url);
/* "https://host/path" made into a source's base URL: https added if there is no scheme,
 * a '/' at the end; "github.com/OWNER/REPO" becomes the repository's almanac/ folder.
 * False if it isn't a URL. */
bool store_source_url(const char *typed, char *out, int cap);

/* The key's fingerprint: eight groups of four consonants (as `almanac-store` prints). */
void store_fingerprint(const uint8_t key[STORE_KEY_BYTES], char out[40]);

/* The source an installed app came from; false if none is known. */
bool store_origin(const char *id, char *url, int cap);
void store_set_origin(const char *id, const char *url); /* NULL url: forget it */

/* ---- A download: into memory, or into a file (its SHA-256 worked out as it comes) ---- */

typedef enum { STORE_GET_IDLE, STORE_GET_BUSY, STORE_GET_DONE, STORE_GET_FAILED } store_get_state_t;

typedef struct {
    http_t http;
    store_get_state_t state;
    char req[1024];
    int fd; /* the file, or -1 */
    sha256_t sum;
    uint8_t digest[32];
    char error[80];
} store_get_t;

/* Starts GET url into buf (cap bytes, NUL added), or into the file `path` when it is not
 * NULL (buf unused). limit: the largest body. False (state FAILED, error set) if it
 * can't start: no Wi-Fi, a bad URL. */
bool store_get(store_get_t *g, const char *url, char *buf, int cap, const char *path,
               int32_t limit);
/* Its EVT_NET events; true if the event was this download's. */
bool store_get_handle(store_get_t *g, const evt_t *e);
void store_get_tick(store_get_t *g);
void store_get_cancel(store_get_t *g);
/* Bytes so far. */
int store_get_bytes(const store_get_t *g);

#endif
