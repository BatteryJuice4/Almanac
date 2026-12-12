# Beaming between Almanacs

Beaming sends one record (a memo, contact, event or to-do), or a card app (since
2026-12-09), from one Almanac to another over Bluetooth Low Energy, NFC or infrared, the
way older PDAs beamed. Version 1 is
described here. Change it only in ways older devices ignore (see "Compatibility").

Code: `firmware/os/beam.c` (format, sending dialog, receiving),
`firmware/port/rp2350/radio_bt.c` (Bluetooth transport) and `firmware/os/nfcbeam.c` (NFC). Each app exports and imports its own
records (`addr_db_export/import`, `dbk_db_export/import`, `todo_db_format/parse`). Tests:
`tests/unit/test_beam.c`, the beaming parts of `test_address.c`, `test_datebook.c` and
`test_todo.c`, and `tests/ui/bluetooth.txt` (memos) and `tests/ui/beam.txt` (the rest).

## What the user sees

- **Sending:** Memo Pad ▸ Record ▸ Beam Memo, Address (a card's view or edit screen) ▸
  Record ▸ Beam Address, Date Book's Event Details ▸ Record ▸ Beam Event, To Do's item
  form ▸ Record ▸ Beam Item. If Bluetooth is off, the app offers to
  turn it on. It then lists the Almanacs nearby, the user picks one and taps Send. The
  sender reports "Sent" once the other device has the whole record, before its user
  answers.
- **Sending an app:** hold a card app's icon in the launcher ▸ Beam... (the same dialog,
  titled "Beam App"). The package's files go; its data in `PDA/appdata/<id>/` never does.
- **Receiving an app:** "Install the app "Units" 1.2 from Sam's PDA?", or, if it is
  installed, "Replace Tiles 1.0 with 2.0 from Sam's PDA? Its data is kept." Yes installs
  it (the old copy is swapped out only once the new one is complete and its manifest
  reads) and opens the launcher. A damaged package is refused before asking.
- **Receiving:** while Bluetooth is on, any app can be interrupted by "Accept the memo
  "Lunch?" from Sam's PDA into Memo Pad?". Yes stops the current app (it saves first),
  stores the record, and opens it in its app. No discards it. Until the question is
  answered, other beams get "busy". A contact opens on its card, an event shows its day
  in Date Book, a to-do item is added to the list.

## Bluetooth transport

| Item | Value |
|---|---|
| Beam service UUID | `7d1b0001-5c3e-4a8f-9b2e-6f1d8a3c4e50` (our own) |
| Beam characteristic | `7d1b0002-5c3e-4a8f-9b2e-6f1d8a3c4e50`, Write (with response) |
| Security | Encrypted link required (LE Secure Connections, "just works", no bonding) |
| Advertising | Connectable, ~1 s interval, service UUID in the advertisement, device name in the scan response |
| Largest beam | 262,144 bytes (256 KB, `HAL_BT_BEAM_MAX`, in PSRAM), header included; 8192 before 2026-12-09, so an older receiver answers "too big" to anything larger |

The sender writes these packets to the beam characteristic, in order. The first byte of
each write says what kind of packet it is:

| First byte | Packet | Rest of the write |
|---|---|---|
| `0x01` | START | total length, u32 little-endian |
| `0x02` | DATA | the next bytes of the beam (up to MTU − 4 per write) |
| `0x03` | END | CRC-32 (IEEE, as zlib) of the whole beam, u32 little-endian |

The receiver answers each write with success or one of these ATT errors:

| Error | Meaning |
|---|---|
| `0x80` | Busy: it is holding another beam |
| `0x81` | Too big |
| `0x82` | Bad packet, or the length or CRC did not match |
| `0x0F` (insufficient encryption) | The link is not encrypted yet (BTstack's client encrypts first) |

A beam is complete when END is accepted. A disconnection before END discards the
partial beam.

## NFC transport

Holding two Almanacs back to back (added 2026-11-25). The same beam bytes as over
Bluetooth; NFC only finds the other device and carries small beams.

- **Receiving: the beam inbox.** While a device is on and nothing else uses NFC (the NFC
  app, its own Beam dialog), it acts as an NFC Forum Type 4 tag (ISO-DEP, NDEF
  application, writable, NDEF file of 2,112 bytes). Its NDEF message is one MIME record
  of type `application/vnd.almanac.inbox` whose payload is text:

  ```
  almanac-inbox 1
  name: Ray's PDA
  max: 2048
  bt: 02:50:44:41:00:09 1
  ```

  `name` is its Bluetooth name, `max` the largest beam it takes over NFC, and `bt` (only
  while its Bluetooth is on) its address and address type (0 public, 1 random). Unknown
  lines are ignored.
- **Sending.** Beam's dialog reads a tag held to the device a few times a second. If it
  is an inbox and the beam is at most 2,048 bytes (and at most `max`), it writes an NDEF
  message of one MIME record of type `application/vnd.almanac.beam` whose payload is the
  beam, in the usual Type 4 way (NLEN 0, the data, then NLEN). Bigger beams go over
  Bluetooth to the inbox's `bt` address (the sender turns its own Bluetooth on if it is
  off); without one, the sender says to turn Bluetooth on on the other device.
- **Received.** When the sender's field goes and the inbox was written, the receiver
  reads the beam record and asks the user exactly as for a Bluetooth beam. It stops
  listening until the question is answered, then listens again with a fresh inbox.
- Anything else written into the inbox, or a write cut short, is dropped.
- The dialog shows "Hold the backs together, or pick one:" above the Bluetooth list; on
  a device without NFC it looks as before.

## Infrared transport

Pointing the top of one Almanac at another's, up to about a metre apart (added
2026-11-26). The same beam bytes as over Bluetooth, over IrDA SIR at 115.2 kbit/s (a
Vishay TFDU4101 transceiver). Only the physical layer is IrDA's: the protocol on top is
our own, not IrLAP/IrLMP/IrOBEX, so it does not talk to old Palms or phones (that stack
could be added later, an estimated 6–10 KB more). Code: `firmware/os/irlink.c` (frames and
protocol), `firmware/os/irbeam.c` (the service), `firmware/port/rp2350/irda_pio.c` +
`irda.pio` (PIO encoder and decoder). Tests: `tests/unit/test_irlink.c`,
`tests/ui/irbeam.txt`.

- **Frames:** IrDA's SIR wrapping. `0xC0` (sent twice), the payload with `0xC0`, `0xC1`
  and `0x7D` escaped as `0x7D` then the byte XOR `0x20`, a 16-bit FCS (CRC-16/X.25,
  initial `0xFFFF`, inverted, low byte first: IrLAP's), then `0xC1`. A frame with a bad
  FCS is ignored.
- **Payload:** version byte `0x01`, a type byte, then its fields (numbers u32
  little-endian; names in UTF-8, at most 32 bytes, to the end of the frame):

| Type | From | Fields |
|---|---|---|
| `P` probe | sender | its name |
| `R` ready | receiver | largest beam it takes (u32), its name |
| `B` busy | receiver | its name; it holds a beam its user has not answered |
| `S` start | sender | beam length (u32), CRC-32 of the beam (u32, as zlib) |
| `D` data | sender | chunk number (u8, from 0, counting on from 255 to 0 again: beams past 96 KB have more than 256 chunks), up to 384 bytes of the beam |
| `A` ack | receiver | `0xFF` for start, else the chunk number |
| `T` too big | receiver | none |
| `N` damaged | receiver | none: the whole beam's CRC-32 did not match |

- **Exchange (half duplex, stop and wait):** the sender probes every 250 ms until a
  receiver answers `R` (or `B`, or a too-small maximum: it stops and says so). Then `S`,
  then each `D` in turn, each waiting for its `A`; a frame not answered within 150 ms is
  sent again, up to 6 times, then the sender gives up ("Lost it"; the dialog looks again).
  A repeated `D` (its ack was lost) is acked again, also after the last one. After the
  last chunk the receiver checks the CRC-32 and answers `A` (then asks its user, as for
  Bluetooth) or `N`. A receiver that hears nothing for 1 s mid-beam drops it.
- **Who listens:** every Almanac with the transceiver, while it is on (it shuts down,
  under 1 µA, while the device is off). While it holds an unanswered beam it answers `B`.
- **The dialog** says "Point it at the other one, or pick one:" (with NFC too: "Point at
  it, hold back to back, or pick:"); it looks over infrared from the moment it opens, and
  Bluetooth or NFC is not needed. Picking an Almanac in the list and tapping Send stops
  looking over infrared.

## Beam format

A text header, then a blank line, then the record:

```
PDA-BEAM 1
kind: memo
title: Shopping list
from: Ray's PDA
length: 25

Shopping list
milk, eggs
```

- The first line is exactly `PDA-BEAM 1`.
- The header lines are `key: value`, one per line, in UTF-8 with LF line endings.
  Values are one line, at most 40 bytes.
- `kind` is one of `memo`, `contact`, `event`, `todo`, `app`.
- `id` and `version` (kind `app` only, after `title`): the package's id (its folder
  `<id>.pda`) and its manifest's version.
- `title` is shown in the receiver's question. `from` is the sender's Bluetooth name.
- `length` is the size of the body in bytes, and must match exactly.
- The body is the record in the format its app stores:

| Kind | Body |
|---|---|
| memo | The memo's Markdown text |
| contact | Exactly one vCard (`BEGIN:VCARD` … `END:VCARD`), as stored in `contacts.vcf` (any version the Address Book reads). An unchanged card is sent byte for byte, photo and unknown lines included |
| event | One iCalendar object: `BEGIN:VCALENDAR`, the `VTIMEZONE` of the event's zone if it has one, the `VEVENT`, and any other `VEVENT`s with the same UID (moved dates of a repeating event), `END:VCALENDAR` |
| todo | One to-do as a JSON object, as in `todo.json` (`text`, `done`, `priority`, optional `due` and `private`) |
| app | The package's files: for each, a line `file: <path> <length>`, then its bytes, then a newline. Paths are relative to the package folder, `/` between folders (at most 3 folders deep), each part printable and not starting with `.`; at most 128 files; hidden files are not sent. It must hold `manifest.json` |

Receiving:

- **contact:** refused unless it is exactly one card. Appended to `contacts.vcf`.
- **event:** the `VEVENT`s, and any `VTIMEZONE` whose TZID the file does not have yet,
  go in before the file's last `END:VCALENDAR` (a new calendar if there is no file).
  The rest of the file is kept byte for byte. If the event's UID is already in the
  file, the copy's UID gets `-beam<time>` added, so the two stay separate events.
- **todo:** refused unless it is an object with non-empty `text`. Added to `todo.json`.
- **app:** refused unless the id is a valid package id and the body follows the rules
  above. Unpacked into `PDA/apps/.incoming`, its manifest read as the launcher reads it,
  then moved to `PDA/apps/<id>.pda` (an installed copy moved aside first and deleted
  after, or put back if the move fails). `os/beam_app.c`, `tests/unit/test_beam.c`,
  `tests/ui/beamapp.txt`.

## Compatibility

- Receivers ignore header keys they do not know, so new keys can be added in version 1.
- A kind the receiver does not know is refused with a message to its user ("sent
  something this device cannot receive yet").
- Anything that older receivers would get wrong needs `PDA-BEAM 2`. They refuse it.
