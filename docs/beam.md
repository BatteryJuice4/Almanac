# Beaming between Pico PDAs

Beaming sends one record (a memo, contact, event or to-do) from one Pico PDA to another
over Bluetooth Low Energy, the way older PDAs beamed over infrared. Version 1 is
described here. Change it only in ways older devices ignore (see "Compatibility").

Code: `firmware/os/beam.c` (format, sending dialog, receiving) and
`firmware/board/bt_pico.c` (Bluetooth transport). Tests: `tests/unit/test_beam.c`,
`tests/ui/bluetooth.txt`.

## What the user sees

- **Sending:** an app's Record menu ▸ Beam ... If Bluetooth is off, the app offers to
  turn it on. It then lists the Pico PDAs nearby, the user picks one and taps Send. The
  sender reports "Sent" once the other device has the whole record, before its user
  answers.
- **Receiving:** while Bluetooth is on, any app can be interrupted by "Accept the memo
  "Lunch?" from Sam's PDA into Memo Pad?". Yes stops the current app (it saves first),
  stores the record, and opens it in its app. No discards it. Until the question is
  answered, other beams get "busy".

## Bluetooth transport

| Item | Value |
|---|---|
| Beam service UUID | `7d1b0001-5c3e-4a8f-9b2e-6f1d8a3c4e50` (our own) |
| Beam characteristic | `7d1b0002-5c3e-4a8f-9b2e-6f1d8a3c4e50`, Write (with response) |
| Security | Encrypted link required (LE Secure Connections, "just works", no bonding) |
| Advertising | Connectable, ~1 s interval, service UUID in the advertisement, device name in the scan response |
| Largest beam | 8192 bytes (`HAL_BT_BEAM_MAX`), header included |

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
- `kind` is one of `memo`, `contact`, `event`, `todo`.
- `title` is shown in the receiver's question. `from` is the sender's Bluetooth name.
- `length` is the size of the body in bytes, and must match exactly.
- The body is the record in the format its app stores:

| Kind | Body |
|---|---|
| memo | The memo's Markdown text |
| contact | One vCard 3.0 (`BEGIN:VCARD` … `END:VCARD`). *Not implemented yet* |
| event | One iCalendar object with one VEVENT. *Not implemented yet* |
| todo | One to-do as a JSON object, as in `todo.json`. *Not implemented yet* |

## Compatibility

- Receivers ignore header keys they do not know, so new keys can be added in version 1.
- A kind the receiver does not know is refused with a message to its user ("sent
  something this device cannot receive yet").
- Anything that older receivers would get wrong needs `PDA-BEAM 2`. They refuse it.
