/*
 * ndef.h — NFC Data Exchange Format: the records tags and phones exchange (a web link,
 * text, a contact, Wi-Fi details...). Written from the NFC Forum's published record
 * layout; no allocation.
 */
#ifndef PDA_OS_NDEF_H
#define PDA_OS_NDEF_H

#include <stdbool.h>
#include <stdint.h>

/* Type Name Format (the record header's low 3 bits). */
enum {
    NDEF_TNF_EMPTY = 0,
    NDEF_TNF_WELL_KNOWN = 1, /* "U" link, "T" text, "Sp" smart poster, "Hs" handover */
    NDEF_TNF_MIME = 2,       /* e.g. "text/vcard" */
    NDEF_TNF_URI = 3,
    NDEF_TNF_EXTERNAL = 4, /* "android.com:pkg", our "almanac.app:beam" */
    NDEF_TNF_UNKNOWN = 5,
    NDEF_TNF_UNCHANGED = 6,
};

typedef struct {
    uint8_t tnf;
    bool chunked;
    uint8_t type_len;
    const uint8_t *type;
    uint8_t id_len;
    const uint8_t *id;
    uint32_t len;
    const uint8_t *payload;
} ndef_rec_t;

typedef struct {
    const uint8_t *msg;
    uint32_t len, pos;
    bool done, err;
} ndef_iter_t;

void ndef_iter_init(ndef_iter_t *it, const uint8_t *msg, uint32_t len);
/* The next record; false at the end, or if the message is malformed (it->err). */
bool ndef_next(ndef_iter_t *it, ndef_rec_t *out);
/* True if the whole message parses. Counts its records into *n (may be NULL). */
bool ndef_valid(const uint8_t *msg, uint32_t len, int *n);

/* True if the record has this TNF and type. */
bool ndef_is(const ndef_rec_t *r, uint8_t tnf, const char *type);

/* A one-line description for people: "Link: https://...", "Text: ...", "Contact",
 * "Wi-Fi: Home", "MIME image/png (12 KB)". */
void ndef_describe(const ndef_rec_t *r, char *out, int cap);
/* A link record's full URI (its prefix code expanded). False if not a link. */
bool ndef_uri(const ndef_rec_t *r, char *out, int cap);
/* A text record's text (language code skipped). False if not text. */
bool ndef_text(const ndef_rec_t *r, char *out, int cap);

/* Building a message: add records, then ndef_w_finish(). */
typedef struct {
    uint8_t *buf;
    uint32_t cap, len;
    uint32_t last; /* offset of the last record's header, or UINT32_MAX */
    bool err;      /* it did not fit */
} ndef_writer_t;

void ndef_w_init(ndef_writer_t *w, uint8_t *buf, uint32_t cap);
void ndef_w_add(ndef_writer_t *w, uint8_t tnf, const char *type, const uint8_t *id, uint8_t id_len,
                const uint8_t *payload, uint32_t len);
void ndef_w_uri(ndef_writer_t *w, const char *uri);
void ndef_w_text(ndef_writer_t *w, const char *lang, const char *text);
void ndef_w_mime(ndef_writer_t *w, const char *mime, const uint8_t *data, uint32_t len);
/* Marks the last record as the end. Returns the message length, or -1 if it did not fit
 * (or is empty). */
int ndef_w_finish(ndef_writer_t *w);

/* Type 2 tags hold the message in a TLV (tag 0x03) from page 4. */
bool ndef_t2_find(const uint8_t *mem, uint32_t size, uint32_t *off, uint32_t *len);
/* Writes the TLVs for `msg` (NDEF TLV + terminator) into out. Bytes written or -1. */
int ndef_t2_wrap(const uint8_t *msg, uint32_t len, uint8_t *out, uint32_t cap);

#endif
