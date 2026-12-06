/*
 * qr.h — what a scanned code's text is (docs/qr.md): its kind, and parsers for the
 * formats the Almanac reads itself: WIFI:, MECARD: (to a vCard) and our ALMANAC: header,
 * with multi-part codes joined. No UI here; vCard, iCalendar and to-do bodies go to the
 * apps' own parsers.
 *
 * Every function takes the text with its length (not NUL-terminated) and never reads
 * past it; codes longer than QR_TEXT_MAX are refused before parsing.
 */
#ifndef PDA_OS_QR_H
#define PDA_OS_QR_H

#include <stdbool.h>
#include <stdint.h>

#define QR_TEXT_MAX   4096  /* one code */
#define QR_JOINED_MAX 16384 /* a multi-part code's joined body */
#define QR_PARTS_MAX  16
#define QR_HEADER_MAX 512   /* an ALMANAC: header line */

typedef enum {
    QR_TEXT,    /* anything else */
    QR_WIFI,    /* WIFI: */
    QR_VCARD,   /* BEGIN:VCARD */
    QR_MECARD,  /* MECARD: */
    QR_EVENT,   /* iCalendar with a VEVENT */
    QR_TODO,    /* iCalendar with a VTODO */
    QR_LINK,    /* http:// https:// */
    QR_DETAIL,  /* tel: mailto: SMSTO: geo: */
    QR_ALMANAC, /* ALMANAC: */
} qr_kind_t;

qr_kind_t qr_classify(const char *s, int n);

/* ---- WIFI: ---- */
typedef struct {
    char ssid[33];
    char pass[64];
    char sec[8]; /* "WPA", "WEP", "SAE", "nopass" (also for a missing T) */
    bool hidden;
} qr_wifi_t;

/* False if it is not a WIFI: code or has no network name, or a field is too long. */
bool qr_parse_wifi(const char *s, int n, qr_wifi_t *out);

/* ---- MECARD: ---- */
/* Writes a vCard 3.0 for it into out (NUL-terminated). Returns its length, or -1 (not a
 * MECARD, no name, or out too small). */
int qr_mecard_to_vcard(const char *s, int n, char *out, int cap);

/* ---- ALMANAC: ---- */
enum { QR_OK = 0, QR_EBAD = -1, QR_ENEWER = -2, QR_EBIG = -3 };

typedef struct {
    int version;
    char open[64]; /* OPEN */
    char kind[32]; /* KIND, "" if none */
    char title[64];
    char id[9]; /* ID of a multi-part code */
    int part, parts; /* PART=part/parts; 1/1 for a single code */
    const char *body; /* in the caller's text */
    int body_n;
    char header[QR_HEADER_MAX]; /* the header line's fields (after "ALMANAC:1"), raw */
    int header_n;
} qr_alm_t;

/* QR_OK, QR_ENEWER (a later version: nothing else is filled), QR_EBAD (no OPEN, a bad
 * PART/ID, a header too long). */
int qr_parse_almanac(const char *s, int n, qr_alm_t *out);

/* A header field's value, unescaped, into out (cut to fit). Returns the value's whole
 * length (so a longer one can be refused), or -1 if absent. */
int qr_alm_field(const qr_alm_t *a, const char *key, char *out, int cap);

/* ---- Joining PART=i/n codes ---- */
typedef struct {
    qr_alm_t first; /* the header of the first part that arrived (body not used) */
    char *buf;      /* QR_JOINED_MAX bytes, the caller's: bodies as they arrive */
    int used;
    uint16_t off[QR_PARTS_MAX], len[QR_PARTS_MAX];
    uint32_t have; /* bit per part */
} qr_join_t;

enum { QR_JOIN_MORE = 1, QR_JOIN_DONE = 2, QR_JOIN_AGAIN = 3 };

void qr_join_init(qr_join_t *j, char *buf);
/* Adds a part. QR_JOIN_MORE: waiting for others (also a repeat of one already read);
 * QR_JOIN_DONE: all in; QR_JOIN_AGAIN: it belonged to another code, so the earlier parts
 * were dropped and this one started a new set; QR_EBIG: too big together (the set is
 * dropped). */
int qr_join_add(qr_join_t *j, const qr_alm_t *a);
int qr_join_count(const qr_join_t *j); /* parts read so far */
/* The joined body into out (QR_JOINED_MAX + 1 bytes); returns its length. */
int qr_join_body(const qr_join_t *j, char *out, int cap);

#endif
