# PDA Link — the phone and computer link protocol (version 1)

A paired phone (the companion app, later) or a Chrome web page (Web Bluetooth,
`phone/web/`) talks to an Almanac over Bluetooth LE with this protocol: it sets the clock,
shows phone notifications, and syncs memos, contacts, events and to-dos. The PDA is the
GATT server (peripheral); the phone or computer is the client.

## GATT

| | UUID | Properties |
|---|---|---|
| Service "PDA Link" | `7d1b0010-5c3e-4a8f-9b2e-6f1d8a3c4e50` | |
| Request | `7d1b0011-5c3e-4a8f-9b2e-6f1d8a3c4e50` | write (with response) |
| Response | `7d1b0012-5c3e-4a8f-9b2e-6f1d8a3c4e50` | notify |

Both characteristics need an **encrypted, authenticated (MITM) link with a bonded
device**. Reading or writing them from a device that is not paired makes the client pair
(Chrome and Android do this by themselves). The PDA only accepts that pairing while its
**Pair Phone** dialog is open (Settings ▸ Bluetooth): it shows a 6-digit passkey, which
the user types on the phone. At other times the pairing is refused. One phone is paired
at a time; pairing another replaces it.

Every Almanac also advertises its beam service (`7d1b0001-…`, docs/beam.md), which is
what a Web Bluetooth page filters on; the link service is listed in `optionalServices`.

## Packets

Messages are cut into packets the same way beams are. The first byte of each GATT write
(client to PDA) or notification (PDA to client) says what it is:

| Byte | Packet | Rest |
|---|---|---|
| `0x01` | START | u32 little-endian: the message length in bytes (1 to 8192) |
| `0x02` | DATA | the next bytes of the message |
| `0x03` | END | u32 little-endian: CRC-32 (IEEE, as zlib) of the whole message |

A DATA packet carries at most ATT MTU − 3 − 1 bytes. The client sends one request at a
time and waits for its response before the next. A request that breaks the rules (DATA
before START, too long, wrong CRC) is refused with an ATT error on the write
(`0x82`); `0x80` means the PDA is busy (its message buffer holds a beam): retry
after a second.

## Messages

A message is UTF-8 text: a first line, header lines `key: value`, a blank line, then a
body of exactly `length` bytes (no `length` header = no body). Lines end in `\n`.
Unknown headers are ignored, so newer clients and PDAs can add some.

```
PDA-LINK 1
op: get
kind: contact
id: 4
rev: 9c1a33f0

```

```
PDA-LINK 1
status: ok
length: 74

BEGIN:VCARD
VERSION:3.0
...
```

A response has `status: ok` or `status: error` with `error:` one of

| error | meaning |
|---|---|
| `bad-request` | not a request this PDA understands |
| `busy` | try again shortly |
| `no-sync` | a sync operation, but no sync session is open (send `sync-start`) |
| `no-card` | no memory card: there is nothing to sync |
| `not-found` | no item with that id |
| `changed` | `rev` does not match: the data changed since `list`; list again |
| `refused` | the user declined, or the data cannot be changed (a damaged file is read-only) |
| `too-big` | the item does not fit in a message, or the PDA's memory, or the app's limit (memos: 4095 bytes) |
| `full` | the app holds no more items (Memo Pad: 2,000 memos; To Do List: 1,000 items). Memos up to 16 KB are kept, but one message carries at most 8 KB, so longer memos answer `too-big` |

and possibly `message:` with text for a person.

## Operations

### Any time

| op | request | response |
|---|---|---|
| `hello` | `client:` a name (e.g. "Chrome on Pixel 8") | `name:` the PDA's name, `api: 1`, `kinds: memo contact event todo`, `time:` UTC seconds, `sync: open` or `closed` (battery level comes with the battery hardware) |
| `time` | `utc:` seconds since 1970 (UTC) | sets the clock |
| `device` | | `format: 1`; body = the device summary (below), for Almanac Desktop's Device page |
| `notify` | `app:` (e.g. "Messages"), `title:`; body = the text | shown on the PDA at once and kept in the Phone app's list (the last 10; text cut to 240 bytes) |

### Sync session

`sync-start` (with `client:`) stops the running app (it saves) and opens the **Phone
Sync** screen, which answers the operations below until `sync-end` or until the link
drops (or the user taps Cancel: later requests get `no-sync`). The response comes once
the screen is open. (The power manager must not turn the PDA off during a session.)

| op | request | response |
|---|---|---|
| `list` | `kind:` memo, contact, event or todo; `from:` first index (default 0) | `rev:`, `count:` items in all, `more:` the next `from` if the body did not hold them all; body: one line per item, `id` TAB `title` |
| `get` | `kind:`, `id:`, `rev:` | body: the item |
| `put` | `kind:`; body: the item; to replace one, also `id:` and `rev:` | `id:` of the item, `rev:` the new revision |
| `delete` | `kind:`, `id:`, `rev:` | `rev:` the new revision |
| `sync-end` | | closes the screen; the PDA returns to the app that was open |

Items are in the same open formats as the files on the card and in beams, including
each record's stable ID and change time (contacts: `UID`, `REV`; events: `UID`,
`LAST-MODIFIED`; to-dos: `"id"`, `"changed"`; `docs/decisions.md` 2026-11-24). The `id`
below is still a position, used only within one session:

| kind | body | id |
|---|---|---|
| `memo` | the memo's Markdown, without the file's final newline; a private memo starts with the line `<!-- private -->` as in the file, and a `put` without it saves the memo as not private | its file name (`0003.md`); stable |
| `contact` | one vCard | its position in `contacts.vcf` |
| `event` | an iCalendar object (`VCALENDAR` with the event, its `VTIMEZONE` and moved dates) | its position in `datebook.ics` |
| `todo` | one JSON object as in `todo.json` | its position in the (sorted) list |

`rev` is a CRC-32 of the kind's file (memos: of the folder's names and sizes), in 8 hex
digits. Positions change when items are added or deleted, so after `put` or `delete`
the client lists again before using other ids. A `put` with an `id` replaces that item
(for contacts and events: the old one is removed and the new one added at the end). A
`put` of an event whose UID is already in the calendar gets a new UID.

## Device summary

`os/devinfo.c` describes the device in one JSON object (2026-12-18), for Almanac Desktop's Device
page. It is the body of the `device` answer, and is also written to the card as
`PDA/.device.json` when USB sync starts and after `sync-end`, so a PC that reads the card gets it.

```json
{"format": 1, "time": 1797588000, "name": "Almanac", "os": "v0.9-123-gabc", "api": 62,
 "battery": {"percent": 66, "mv": 3900, "source": "battery", "charging": false, "full": false,
             "hours_left": 140},
 "card": {"total_kb": 31154688, "free_kb": 30408704}, "flash": {"total_kb": 8192, "free_kb": 8000},
 "apps": [{"id": "tally", "name": "Tally", "version": "1.0", "native": false}],
 "power": [[1797580000, 8, 67], [1797588000, 6, 66]]}
```

`source` is `battery`, `usb` or `pad`; -1 means not known. `power` is the power history
(`os/powerlog.h`) of up to the last 14 days, oldest first: time, kind (pda.h's `PDA_PWR_*`: 6 plugged
in, 7 unplugged, 8 a reading...) and percent; it is cut to what fits the message (the newest kept).
Readers ignore keys they do not know; a new key does not change `format`.

## Over Wi-Fi

Almanac Desktop syncs over Wi-Fi with the same messages (`os/linknet.c`, 2026-12-18). It is off
until the user turns on **Settings ▸ Desktop Sync** (setting `wifisync.on`). While it is on and
the device has joined a network, it listens on **TCP port 4744** and announces itself by mDNS as
service `_almanac-link._tcp`, instance name = the device's name, TXT `id=<device id>` (16 hex
digits, made once) and `v=1`. Desktop can also be given the address by hand. One computer is
connected at a time; another gets `error: busy` while a sync session from any transport runs.

**Frames.** Each message is a 4-byte little-endian length and then the message, the same text as
over Bluetooth but whole: up to 24 KB (`LINKNET_MAX`), which the `hello` reply gives as `max:`.

**Before a session** messages are plain and only these are taken:

| op | sent with | answer |
|---|---|---|
| `hello` | | `name`, `device-id`, `api` |
| `pair` | `client` (the computer's name), `client-id` (16 hex, made once), `key` (its X25519 key, 64 hex) | only while Desktop Sync ▸ Pair Computer... is open, else `error: refused`; `key`, `commit` (64 hex), `device-id`, `name` |
| `pair-nonce` | `nonce` (32 hex) | `nonce`; the device shows the code |
| `pair-done` | | when the device's user taps Pair: `status: ok`; Cancel: `error: refused` |
| `session` | `client-id`, `nonce` | `nonce`, `device-id`, `name`; every later frame is sealed. A computer not paired gets `error: not-paired` |

**Pairing** is numeric comparison with a commitment (as Bluetooth's): the device commits to its
nonce, `commit = HMAC-SHA256(nonce_dev, "almanac-commit" | key_dev | key_pc)`, before it sees the
computer's nonce. Both work out `code = SHA-256("almanac-code" | key_pc | key_dev | nonce_pc |
nonce_dev)`, the first four bytes big-endian mod 1,000,000, shown as "123 456", and **both users
confirm** that the numbers match. The pairing key is `HMAC-SHA256(X25519 shared secret,
"almanac-pair" | everything above)`. The device keeps up to four computers in `/flash/linkpc.txt`
(`device <id>`, then `pc <client-id> <key> <name>` lines); Forget removes one. A go-between gets
different codes on the two screens.

**A session** has its own keys, `HMAC-SHA256(pairing key, "almanac-pc" | n_pc | n_dev)` for what
the computer sends and `"almanac-dev"` for what the device sends, from two fresh nonces. Each frame
is AES-256-GCM: the IV is four zero bytes and the frame's count (from 0, each direction) as 8 bytes
little-endian, then the ciphertext and the 16-byte tag. A frame that does not open, or comes out of
order, ends the connection. The cryptography is `os/linksec.c` (X25519 `os/x25519.c`, RFC 7748),
shared with Desktop and checked by `tests/unit/test_linksec.c`.

## Versions

The first line carries the protocol version. A PDA answers a request with a higher
version it does not know with `status: error`, `error: bad-request`, `api: 1`, so the
client can fall back.
