/*
 * store_idx.h — an app store source's catalog (docs/store.md): `index.json`, checked
 * against `index.sig` (Ed25519, os/ed25519.h) with the source's key, then read into a list.
 *
 * Entries the device can't use are left out and counted: kinds it doesn't know (plugins,
 * later), bad ids, sums that aren't 64 hex digits. Entries needing a newer pda.h ("api"
 * above PDA_API_VERSION or "revision" above PDA_API_REVISION) are kept, marked `too_new`,
 * so the Store can say why.
 */
#ifndef PDA_OS_STORE_IDX_H
#define PDA_OS_STORE_IDX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "os/pkg.h"

#define STORE_KEY_BYTES 32
#define STORE_SIG_BYTES 64

enum {
    STORE_NEEDS_NET = 1 << 0,
    STORE_NEEDS_RECORDS = 1 << 1,
    STORE_NEEDS_TRACKS = 1 << 2,
    STORE_NEEDS_MIC = 1 << 3,
};

typedef struct {
    char id[PKG_ID_MAX + 1];
    char name[40];    /* in the user's language when the catalog has it */
    char version[16];
    char author[40];
    char summary[96];
    char category[24]; /* the first of "categories" */
    char languages[32]; /* "en de fr" */
    char updated[12];  /* YYYY-MM-DD */
    uint16_t api;      /* pda.h's major version (the manifest's "api") */
    uint16_t revision; /* the lowest pda.h revision it needs (0: any) */
    bool too_new;      /* api > PDA_API_VERSION or revision > PDA_API_REVISION, or: */
    bool other_cpu;    /* "machines": a native app without code for this device's processor */
    uint8_t needs;     /* STORE_NEEDS_*: the permissions it asks for */
    /* "uses": the parts it needs and those it only makes use of (HAL_FEAT bits) */
    uint32_t parts, parts_opt;
    uint32_t size;     /* the package file's bytes */
    uint32_t price;    /* 0: free (paid apps later) */
    uint8_t sha256[32], page_sha256[32], icon_sha256[32];
    bool has_page, has_icon;
} store_app_t;

typedef struct {
    char name[40];    /* the source's name */
    char updated[24];
    bool has_next_key; /* the source is moving to this key (signed by the current one) */
    uint8_t next_key[STORE_KEY_BYTES];
    int count;   /* entries in apps */
    int skipped; /* entries left out */
    bool more;   /* apps ran out of room */
} store_idx_t;

/* ---- An app's page (`apps/<id>.json`, checked against the index's page_sha256) ---- */

#define STORE_VERSIONS_MAX 20

/* One version the page offers (the newest first). Its package is checked against
 * `sha256`, trusted because the page's own SHA-256 is in the signed index. */
typedef struct {
    char version[16];
    char date[12]; /* YYYY-MM-DD */
    uint32_t size;
    uint8_t sha256[32];
    uint16_t api, revision;
    bool too_new;     /* api > PDA_API_VERSION or revision > PDA_API_REVISION */
    uint32_t changes; /* what's new in it: an offset into the page's text ("" if none) */
} store_ver_t;

typedef struct {
    uint32_t description; /* offsets into the text given to store_page_parse */
    uint32_t changes;     /* the newest version's */
    store_ver_t versions[STORE_VERSIONS_MAX];
    int nversions; /* 0: a page from before versions were listed */
} store_page_t;

/* Reads a page. Its texts (description, each version's changes; Markdown) are copied into
 * text[0..cap), NUL-terminated, cut short if it runs out; text[0] is "" for missing ones.
 * Versions with a bad sum or version are left out. False if it isn't a page (bad JSON). */
bool store_page_parse(const char *json, size_t len, store_page_t *p, char *text, size_t cap);

/* Whether `sig` is the source's signature of the index's bytes. */
bool store_idx_signed(const void *text, size_t len, const uint8_t sig[STORE_SIG_BYTES],
                      const uint8_t key[STORE_KEY_BYTES]);

/* Reads an index into apps[0..cap). False if it is not a store index at all (bad JSON,
 * no "store": 1, no "apps"). */
bool store_idx_parse(const char *text, size_t len, store_idx_t *idx, store_app_t *apps, int cap);

/* Compares versions: runs of digits as numbers ("1.10" > "1.9"), other characters as
 * text; "1.0.1" > "1.0" and "1.0" > "1.0b" (a letter suffix is a pre-release). Returns
 * < 0, 0 or > 0. */
int store_version_cmp(const char *a, const char *b);

/* 64 hex digits to 32 bytes; false if they aren't. */
bool store_hex32(const char *hex, uint8_t out[32]);

#endif
