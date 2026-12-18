/*
 * seal.h — encrypted private records (docs/private.md).
 *
 * With encryption on (Security ▸ Encrypt Private Records), each text value of a private
 * record is stored sealed: SEAL_MARK followed by base64 of a 12-byte IV, the AES-256-GCM
 * ciphertext of the value as it would have been written (escaped for its format) and the
 * 16-byte tag, with the property's name as associated data. A record's structure stays:
 * its ID, change time, class, dates, repeats and alarm times are not sealed, so sync, the
 * day view and alarms work while it is locked.
 *
 * The key is 32 random bytes. It is stored only wrapped (AES-256-GCM): with a key from the
 * password (PBKDF2-SHA-256, SEAL_PW_ROUNDS), with one from the recovery code shown once
 * when encryption is turned on, and on this device with one from the paired fingerprint
 * reader's secret. The wrapped copies are in SEAL_KEY_FILE on the card, so the card can be
 * opened on Desktop or another Almanac, with a copy in SEAL_KEY_COPY.
 *
 * The key is in memory from an unlock (password, finger or recovery code) until the device
 * turns off or private records are hidden again (seal_forget).
 */
#ifndef PDA_OS_SEAL_H
#define PDA_OS_SEAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SEAL_MARK        "@@SEALED1:"
#define SEAL_MARK_LEN    10
/* Room a sealed value of n bytes needs (marker + base64 of IV, text and tag), with the NUL. */
#define SEAL_GROW(n)     (SEAL_MARK_LEN + (((n) + 28 + 2) / 3) * 4 + 1)
#define SEAL_CODE_LEN    24 /* recovery code letters */
#define SEAL_PW_ROUNDS   20000
#define SEAL_CODE_ROUNDS 2000 /* the code is 110 random bits: fewer rounds will do */
#define SEAL_KEY_FILE    "/sd/PDA/private-key.txt"
#define SEAL_KEY_COPY    "/flash/private-key.txt"
#define SEAL_FINGER_FILE "/flash/private-finger.txt"

/* Encryption is on: there is a key file. */
bool seal_enabled(void);
/* The key is in memory: sealed values open, private records are sealed when written. */
bool seal_ready(void);
/* Changes each time the key comes or goes (lists of names read while locked refresh). */
unsigned seal_generation(void);

/* Does this value start with SEAL_MARK? */
bool seal_is_sealed(const char *value);
/* Seals in[0..len) for property `name` into out (cap bytes, NUL-terminated). False with no
 * key or no room. */
bool seal_text(const char *name, const char *in, size_t len, char *out, size_t cap);
/* Opens a sealed value into out (cap bytes, NUL-terminated); returns its length, or -1
 * (no key, wrong key, damaged, no room: out is ""). */
int seal_open(const char *name, const char *sealed, char *out, size_t cap);
/* The reader's step: a sealed NUL-terminated value is replaced by what it holds (always
 * shorter). 1 opened, 0 not sealed, -1 could not be opened (value is then ""). */
int seal_open_in_place(const char *name, char *value);

/* Unlocking: true if the key was opened (and is now in memory). */
bool seal_unlock_password(const char *pw);
bool seal_unlock_code(const char *code); /* spaces, dashes and case ignored */
bool seal_unlock_finger(const uint8_t fkey[32]);
/* Takes the key out of memory. */
void seal_forget(void);
/* Puts the key aside (on) or back (off) without forgetting it: while held, seal_ready() is
 * false, so records read shut and are written as they were. Almanac Desktop holds it while it
 * syncs, so sealed values are copied exactly as they are. */
void seal_hold(bool on);

/* Turns encryption on with the password: a new key, wrapped with the password, the new
 * recovery code (written to code_out, SEAL_CODE_LEN letters) and the fingerprint key if
 * there is one. The key stays in memory. False if the files could not be written. */
bool seal_enable(const char *pw, char code_out[SEAL_CODE_LEN + 1]);
/* After the password changed (the key in memory): wrapped again with the new one. */
bool seal_rewrap_password(const char *pw);
/* A new recovery code for the key in memory (the old one stops working). */
bool seal_new_code(char code_out[SEAL_CODE_LEN + 1]);
/* Turning encryption off: from seal_begin_off() records are written open while the key
 * still opens them; seal_disable() then removes the key files and forgets the key. */
void seal_begin_off(void);
void seal_cancel_off(void); /* records could not all be opened: it stays on */
void seal_disable(void);

/* The fingerprint reader: a key from its secret (fprint.c). Paired: wraps the key in
 * memory for it; forgotten: removes that copy. */
void seal_finger_paired(const uint8_t fkey[32]);
void seal_finger_forget(void);
bool seal_has_finger(void);

/* "ABCD-EFGH-..." from SEAL_CODE_LEN letters, for showing (cap >= 30). */
void seal_format_code(const char *code, char *out, size_t cap);

/* Tests: base64 both ways (out NUL-terminated; decode returns the length or -1). */
int seal_b64_encode(const uint8_t *in, size_t len, char *out, size_t cap);
int seal_b64_decode(const char *in, size_t len, uint8_t *out, size_t cap);

#endif
