/*
 * addr_db.h — Address Book storage: FS_DATA_DIR/contacts.vcf (vCard 2.1, 3.0 or 4.0).
 *
 * Each card becomes a record with the fields below. Cards nobody changed are saved byte
 * for byte. A changed card is written from its fields, keeping its VERSION and each
 * property's original parameters (TYPE=...), followed by every line the device does not
 * use (PHOTO, a second address or e-mail, X-..., quoted-printable fields) exactly as it
 * was. New cards are vCard 3.0.
 *
 * Fields come from: N (last; first; middle; prefix; suffix), FN, ORG (company; units),
 * TITLE, the first TEL of each kind (CELL -> Mobile, FAX/PAGER/untyped -> Other, WORK,
 * HOME), the first EMAIL, the first ADR, BDAY (apps/address/bday.h) and NOTE.
 *
 * IDs and change times (os/recid.h): UID is the card's stable ID. A card without one
 * (older files) is given one; on the next save a single UID line is added after its
 * BEGIN line and the rest is still copied byte for byte. New and edited cards get
 * REV = the time of the change (UTC). A received card whose UID is already in the file
 * gets a new UID.
 *
 * Memory: only an index is kept (where each card is in the file, its name, the phone
 * shown in the list, flags: about 70 bytes a card, so tens of thousands fit). A card's
 * other fields are read from the file when asked for (the last few are cached), and a
 * changed card is held in full until it is saved. The index is also saved on the card
 * (os/dbindex.h, "contacts"), so the app opens without reading the whole file again.
 *
 * Strings from addr_db_field() for an unchanged card stay valid while no more than three
 * other cards are read (and until the next load or save); copy them to keep them longer.
 *
 * A file that cannot be read, or does not fit in memory, is shown read-only and never
 * overwritten.
 */
#ifndef PDA_APP_ADDR_DB_H
#define PDA_APP_ADDR_DB_H

#include <stdbool.h>
#include <stdint.h>

#define ADDR_FILE "/sd/PDA/contacts.vcf"
#define ADDR_CARDS_MAX 65536 /* more than memory holds: room for a bit each (Find) */

/* Fields shown on the device, in edit-screen order, then hidden ones kept for saving. */
enum {
    ADDR_LAST,
    ADDR_FIRST,
    ADDR_COMPANY,
    ADDR_TITLE,
    ADDR_WORK,
    ADDR_HOME,
    ADDR_MOBILE,
    ADDR_EMAIL,
    ADDR_OTHER,
    ADDR_STREET,
    ADDR_CITY,
    ADDR_STATE,
    ADDR_ZIP,
    ADDR_COUNTRY,
    ADDR_BDAY, /* "1990-05-21", "--05-21": bday.h */
    ADDR_NOTE,
    ADDR_RINGTONE, /* X-ALMANAC-RINGTONE: a call's sound (os/alertsnd.h spec; "" the system's) */
    ADDR_TEXTTONE, /* X-ALMANAC-TEXTTONE: a text's sound (2026-12-28) */
    ADDR_EDIT_FIELDS, /* fields the app edits */
    ADDR_MIDDLE = ADDR_EDIT_FIELDS,
    ADDR_PREFIX,
    ADDR_SUFFIX,
    ADDR_FN,
    ADDR_ORG_REST, /* ORG units, still escaped */
    ADDR_POBOX,
    ADDR_EXT,
    ADDR_VERSION, /* the card's VERSION ("" = new card) */
    ADDR_UID,     /* stable ID (raw value) */
    ADDR_REV,     /* last change, as written (20261124T153000Z) */
    ADDR_FIELDS
};

#define ADDR_F_DIRTY  0x01
#define ADDR_F_LOCKED 0x02 /* a field is too long to edit here: view only, kept as is */
#define ADDR_F_PRIVATE 0x04 /* CLASS:PRIVATE (or CONFIDENTIAL): os/priv.h */
#define ADDR_F_NEWUID  0x08 /* had no UID: one is added when the card is copied */
#define ADDR_F_LF      0x10 /* its BEGIN line ends in a bare LF (for that added line) */
#define ADDR_F_SHUT    0x20 /* private and sealed (os/seal.h), the key not unlocked: its
                               fields read "", it can't be edited, beamed or re-marked */

typedef struct {
    uint32_t list; /* index strings: last, first, company, list phone, its kind, birthday */
    uint32_t text; /* changed or new card: ADDR_FIELDS strings, then the properties'
                      parameters; SP_NONE = unchanged, read from the file */
    uint32_t raw_off, raw_len; /* the card in the file (len 0 = new) */
    uint32_t x_i;              /* changed card: its kept lines */
    uint16_t x_n;
    uint16_t begin_len; /* length of its BEGIN:VCARD line in the file */
    uint8_t flags;
} addr_rec_t;

/* Takes memory from the app heap (all that is free); call once in start(). */
bool addr_db_init(void);
int addr_db_load(void);
/* Closes the file that cards are read from (it stays open between reads, so reading
 * many cards in file order is one pass). Call when done reading: app stop, after a
 * search. Loading, saving and importing close it too. */
void addr_db_close(void);
bool addr_db_writable(void);
/* Writes the file and reloads it (records keep their indexes). 0 or HAL_FS_E*. */
int addr_db_save(void);

int addr_db_count(void);
const addr_rec_t *addr_db_get(int rec);
const char *addr_db_field(int rec, int field);
/* Record at a position in name order. */
int addr_db_sorted(int pos);
/* Position in name order of a record, or -1. */
int addr_db_pos(int rec);
/* First position whose name starts with `prefix` (case-insensitive), else the nearest. */
int addr_db_lookup(const char *prefix);
/* "Last, First", or the company, or "-Unnamed-". */
void addr_db_name(int rec, char *out, int cap);
/* "First Last", or the company. */
void addr_db_full_name(int rec, char *out, int cap);
/* The phone shown in the list (work, mobile, home, e-mail, other: the first one set) and
 * its letter (W, M, H, E, O; 0 and "" if none). Kept in the index: no file read. */
const char *addr_db_list_phone(int rec, char *kind);
/* ADDR_BDAY from the index: no file read. */
const char *addr_db_bday(int rec);

/* Replaces the ADDR_EDIT_FIELDS fields (NULL = ""). Returns false if memory is full. */
bool addr_db_set(int rec, const char *const *fields);
/* Marks a card private or not (written as CLASS:PRIVATE on saving). */
void addr_db_set_private(int rec, bool priv);
/* Encryption turned on or off (os/seal.h): every private card is to be written again,
 * sealed or open (then addr_db_save). Returns how many, or -1 if one is shut. */
int addr_db_reseal(void);
bool addr_db_private(int rec);
/* Adds a card. Returns its index or -1. */
int addr_db_add(const char *const *fields);
void addr_db_remove(int rec);

/* Beaming: one card as vCard text (stored bytes if unchanged). Returns the length, or
 * -1 if it does not fit in cap. */
int addr_db_export(int rec, char *out, int cap);
/* The same for a copy kept elsewhere (Almanac Desktop's sync): a sealed card whose key is not
 * unlocked is copied as stored, still sealed, where addr_db_export refuses it. */
int addr_db_export_kept(int rec, char *out, int cap);
/* The same into an open writer, whatever its size. False if it could not be read. */
struct fs_writer;
bool addr_db_write(int rec, struct fs_writer *w);
/* Appends one received vCard to the file (it must be exactly one card). No database
 * needed; addr_db_load() afterwards shows it as the last record. 0 or an error. */
int addr_db_import(const char *text, int len);

#endif /* PDA_APP_ADDR_DB_H */
