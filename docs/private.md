# Private records and encryption

Private records (Security app, `os/priv.c`) are hidden, masked or shown on the device. With
**Encrypt** on (Security ▸ Encrypt, `os/seal.c`, 2026-12-17) they are also encrypted on the
memory card, so the card alone does not show them.

## The key

One random 256-bit key encrypts every private record. It is kept on the card in
`PDA/private-key.txt`, with a copy in `/flash/private-key.txt` (a card without the file can
still be opened on the device it was made on). The file never holds the key itself, only
copies of it wrapped (AES-256-GCM) by keys made from:

| Line | Made from | PBKDF2-SHA256 rounds | GCM associated data |
|---|---|---|---|
| `password` | the Security password | 20,000 | `password` |
| `recovery` | the 24-letter recovery code (upper case, no dashes) | 2,000 | `recovery` |

```
almanac-private-key 1
# comments
check <first 8 bytes of SHA-256(key), hex>
password <rounds> <salt, 16 bytes hex> <IV12 | wrapped key 32 | tag16, hex>
recovery <rounds> <salt hex> <wrapped hex>
```

The recovery code is 24 letters from `ABCDEFGHJKLMNPQRSTUVWXYZ` (no I or O), about 110
bits, shown once as six groups of four. A **paired fingerprint reader** can open it too: the
key wrapped by HMAC-SHA256(the pairing secret, "almanac seal key") in
`/flash/private-finger.txt` (`finger <wrapped hex>`, associated data `finger`); that file
never goes to the card.

The key stays in RAM from an unlock (the password, a finger, or the code) until the device
turns off (`seal_forget()` in `os.c`).

## What is encrypted

Values, one at a time, so the files keep their shape and the indexes still point at each
record's place in the file:

```
@@SEALED1:<base64 of IV12 | AES-256-GCM ciphertext | tag16>
```

The associated data is the property's name in upper case without parameters (`FN`, `TEL`,
`SUMMARY`, `NOTE`); `text` and `name` in to-dos; `memo` for a memo. A sealed value cannot be
moved to another property without failing its check.

- **Contacts** (`contacts.vcf`) and **events** (`datebook.ics`): every property of a
  `CLASS:PRIVATE` record except those that structure it or are needed to find it by date:
  `BEGIN END VERSION PRODID UID REV CLASS KIND DTSTART DTEND DUE DURATION RRULE RDATE EXDATE
  EXRULE RECURRENCE-ID DTSTAMP LAST-MODIFIED CREATED SEQUENCE STATUS TRANSP TRIGGER ACTION
  REPEAT TZID COMPLETED PERCENT-COMPLETE PRIORITY` (`vt_seal_keeps_open`). So **when** a private
  event happens is visible on the card; what it is, is not.
- **To-dos** (`todo.json`): `text` and the people's `name`s of `"private": true` items.
- **Memos**: a private memo's file is its mark line and then one sealed line holding the
  whole text.
- **Indexes** (`PDA/.index/`): private records' names and summaries are left blank.

Not encrypted: lines too long to seal (over 4 KB, such as a contact's photo) stay as they
were; records that are not private; expenses, sketches, voice memos and other files; file
names and times. Turning encryption off writes every private record open again and
removes the key file.

## Without the key

A sealed record whose key is not unlocked is **shut**: lists show it masked, it cannot be
opened, changed, beamed or sent by Phone Sync, and saves copy it byte for byte.

## On Almanac Desktop

Desktop runs this same code. A card with encryption on opens with its private records shut;
**File ▸ Unlock Private Records…** takes the Security password or the recovery code
(`seal_unlock_password` / `seal_unlock_code`) and the tabs show and edit them, sealed again as
they are saved. **Lock Private Records** forgets the key, as does closing Desktop or opening
another card. Every sync (with a folder, over Wi-Fi or Bluetooth, with calendar accounts) runs
with the key put aside (`seal_hold`), so sealed values travel exactly as they are and nothing is
written open; the command line unlocks with `$ALMANAC_PRIVATE_PASSWORD` for showing and exporting.
