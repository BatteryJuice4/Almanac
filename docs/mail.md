# Mail — the email app (design, version 1)

Decided with the user 2026-12-05 (`docs/decisions.md`): the device fetches and sends mail
**itself over Wi-Fi** (IMAP + SMTP over TLS), with **several accounts**, **plain text**
only, **read, write, reply and forward**, and **checking in the background**. Each message
is a standard **`.eml` file** on the card. Later, Almanac Desktop and the phone link
will also sync the same folders, for accounts the device can't sign in to by itself
(Outlook.com and others that only allow OAuth).

Status (2026-12-05): steps 1–5 done in the simulator (`tests/unit/test_{mime,mail_store,mail}.c`,
`tests/ui/mail.txt`); step 6 written (builds; untested on hardware), its TLS settings tested
on the PC (`tests/unit/test_tls.c`); step 7 (checking while off) written 2026-12-08 in `os/bgwake.c` (`docs/power.md`), untested on hardware. Built in this order (each step tested in the simulator
first):

1. `os/mime.c`: reads and writes messages (RFC 5322 / MIME), with unit tests.
2. `os/mail_store.c`: the folders on the card, the state files and the folder index.
3. `hal_net_*`: TCP connections with TLS. The simulator uses POSIX sockets + OpenSSL
   and can also talk to an **in-process fake server** (`sim/mail_fake.c`) that tests use.
4. `os/mail.c` (the IMAP and SMTP clients and the service that checks, sends and alerts;
   one file, as both clients share its connection and buffers) and `os/mail_acct.c`.
5. `apps/mail`: the app, with screenshot tests in mono and color.
6. The device's `hal_net_*` (`port/rp2350/radio_net.c`): lwIP raw TCP with mbedTLS 3.6 on top
   (not `altcp_tls`, which can only start TLS when connecting, so no STARTTLS), a "net"
   task on core 1, buffers and a 160 KB mbedTLS pool in PSRAM; TLS 1.2, ECDHE with
   AES-GCM or ChaCha20-Poly1305; Mozilla's roots in flash (`assets/gen/ca_roots.c`,
   `tools/mkcaroots.py`), looked up by name through mbedTLS's CA callback
   (`port/rp2350/net_tls.c`). Untested until the board arrives.
7. Checking while the device is off: needs Phase 2 (RTC alarm wake).

## What it can and cannot sign in to

The device signs in with a user name and password (IMAP `LOGIN` / `AUTHENTICATE PLAIN`,
SMTP `AUTH PLAIN` / `LOGIN`), always inside TLS. Big providers no longer accept the
account's normal password from mail programs like this; they need an **app password**
made in the account's security settings:

| Provider | IMAP | SMTP | Sign-in | Notes |
|---|---|---|---|---|
| Gmail | imap.gmail.com 993 TLS | smtp.gmail.com 465 TLS | app password (needs 2-step verification) | Gmail saves sent mail itself: the preset turns "Save sent on server" off |
| Fastmail | imap.fastmail.com 993 TLS | smtp.fastmail.com 465 TLS | app password | |
| iCloud | imap.mail.me.com 993 TLS | smtp.mail.me.com 587 STARTTLS | app-specific password | user name is the address without `@icloud.com` for some accounts (**verify**) |
| Yahoo | imap.mail.yahoo.com 993 TLS | smtp.mail.yahoo.com 465 TLS | app password | |
| Outlook.com / Hotmail | — | — | OAuth 2 only (since 2024, **verify**) | **not on the device**; later through Desktop sync |
| Other (ISP, own server) | entered by hand | entered by hand | password | |

(Hosts and ports above are from each provider's help pages as remembered; **verify** each
before shipping the presets.) OAuth 2 on the device is out: Google's sign-in for devices
without a browser does not cover Gmail's mail scope, and every provider would need its own
registered client ID. Desktop sync (later) covers those accounts instead.

## Accounts

Kept in **internal flash**, `/flash/mail.json`, not on the card, so the passwords are
never on the drive a PC sees (like the Wi-Fi password). Up to **4 accounts**:

```json
{"accounts":[{"id":"fastmail","name":"Fastmail","from":"Ray <ray@example.com>",
  "imap":"imap.fastmail.com","imap_port":993,"imap_sec":"tls",
  "smtp":"smtp.fastmail.com","smtp_port":465,"smtp_sec":"tls",
  "user":"ray@example.com","pass":"...","sent_on_server":true,
  "sig":"Sent from my Almanac"}],
 "check_min":30,"alert":1,"max_kb":50,"keep_days":30,"auto_sync":true,"notify":false}
```

- `id`: the account's folder name on the card (letters, digits, `-`; made from the name
  when the account is added, never changed afterwards).
- `*_sec`: `tls` (TLS from the start, ports 993 / 465), `starttls` (port 143 / 587, then
  STARTTLS; the session stops if the server doesn't offer it), or `none` (only allowed
  for the simulator's fake server; the app never offers it).
- `auto_sync`: timed syncing over Wi-Fi on or off (default on); `check_min`: how often,
  15, 30, 60 or 240 minutes. Shared by all accounts. A file from before `auto_sync`
  (2026-12-05) with `check_min` 0 loads as `auto_sync` off.
- `notify`: an alert for new mail while another app is open (default off).
- `alert`: whether that alert is heard or felt: 0 no, anything else yes (1-3: from when sound
  and vibration were to be chosen here; Settings ▸ Sounds has that choice now).
- `keep_days` (7, 30, 90) and `max_kb`: for all accounts.
- `max_kb`: messages larger than this are downloaded only in part (below).

When a Security password is set (`os/priv.c`), encrypting the account passwords with it
is a possible later step; version 1 stores them as the Wi-Fi password is stored.

## Files on the card

```
PDA/mail/<account>/
  Inbox/<uid>.eml      copies of the server's INBOX, named by IMAP UID
  Inbox/state.json     {"uidvalidity":N,"unseen":[uid,...],"pending":[...]}
  Sent/<n>.eml         sent from this device (local; also APPENDed to the server's Sent
                       folder when "sent_on_server" is on)
  Outbox/<n>.eml       written, waiting to send at the next check
  Drafts/<n>.eml       saved while writing
  Trash/<n>.eml        deleted on this device (emptied after 7 days)
PDA/.index/mail-<account>-<folder>.idx   the folder's list (cache, safe to delete)
```

- Every `.eml` file is a complete RFC 5322 message as the server sent it (or as the device
  wrote it), so any mail program on a PC can open it. Local file names are numbers
  (`fs.h`'s 8.3-friendly style); server copies use the UID.
- `state.json` per server folder: the folder's UIDVALIDITY (if it changes, the local copies
  are thrown away and fetched again), the **unseen** UIDs (unread mail is usually a short
  list; every other message is read), and **pending** changes not yet sent to the server:
  `{"uid":N,"op":"seen"|"unseen"|"delete"}`.
- A **partial** message (bigger than `max_kb`) keeps the server's whole header plus the first
  `max_kb` of its body, with an added header `X-Almanac-Partial: <full size>`. The reader
  shows what text fits and says the rest is on the server; attachments are listed by name
  when their headers arrived.
- The folder index (`os/dbindex.c` style, in `.index/`) holds each file's name, size, time,
  date, sender, subject and flags, so a folder opens without reading every file. Files
  changed by a PC are noticed by their size and time and read again.

Version 1 copies **only INBOX** from the server. Sent, Drafts and Trash are local
(Sent also goes to the server, above). Other server folders: later.

## Reading messages (`os/mime.c`)

- Header lines unfolded; `From`, `To`, `Cc`, `Reply-To`, `Subject`, `Date`, `Message-ID`,
  `In-Reply-To`, `References`, `Content-*`.
- RFC 2047 encoded words (`=?UTF-8?B?...?=`, `Q`), UTF-8 and ISO-8859-1/Windows-1252
  turned into UTF-8; other character sets: ASCII letters kept, the rest shown as `?`.
- Bodies: 7bit / 8bit, quoted-printable, base64.
- `multipart/*` walked depth-first (up to 4 levels): the first `text/plain` part is the
  text; with none, the first `text/html` part turned into text (tags dropped, `<br>`,
  `<p>`, `<li>` and `<div>` as line breaks, common entities decoded, `<style>` /
  `<script>` skipped; since 2026-12-16 also numbered lists, images' alt text in
  brackets, hidden elements such as newsletters' preheaders and tracking pixels left out,
  and links numbered after their text with the list under a `---` line, their `utm_`
  parameters dropped). The message screen shows HTML's italic, bold and headings
  (`mime_body_marks`, the Reader's marks); replies quote plain text (`mime_body`). Other parts are attachments: name and size listed, never opened.
  A `multipart` cut short (a partial message) is read as far as it goes.
- The screen's fonts are ASCII (`ui/font.h`), so display text is **folded to ASCII**:
  accented letters lose the accent (é → e), quotes and dashes become `'` `"` `-`, others
  `?`. The file keeps the original bytes.

## Writing messages

- `text/plain; charset=utf-8; format=flowed` (RFC 3676), lines wrapped at 72, 7bit (the
  device only types ASCII; if a reply quotes non-ASCII text, quoted-printable).
- `Date` (local time with the zone's offset, `os/tz.c`), `Message-ID`
  (`<random.time@domain of From>`), `MIME-Version`, `User-Agent: Almanac Mail`.
- Reply: `Re: ` once, `In-Reply-To` and `References`, the original quoted with `> ` under
  "On <date>, <name> wrote:". Reply All adds the other `To` / `Cc` addresses except the
  account's own. Forward: `Fwd: `, the original's header lines and text inline (no
  attachments in version 1).
- Addresses can be picked from Address Book (contacts with an e-mail).
- Send puts the message in Outbox and starts a send at once if Wi-Fi is connected;
  otherwise it waits for the next check. Bcc goes in the envelope only, never the header.

## The service (`os/mail.c`)

One session at a time, one account after another; never on two connections at once
(memory). A **check** of an account:

1. Connect (TLS), `CAPABILITY`, sign in, `SELECT INBOX`.
2. Send the pending changes: `UID STORE +FLAGS (\Seen)` / `-FLAGS`; a delete is `UID MOVE`
   to the server's Trash (found by `LIST` with `\Trash` (RFC 6154), else `Trash`) when the
   server has MOVE, otherwise `+FLAGS (\Deleted)` and `UID EXPUNGE` (UIDPLUS) or nothing more.
3. `UID SEARCH SINCE <today − keep_days>` → the server's list. Local copies not in it are
   removed (deleted elsewhere, or older than the window). `UID FETCH` of the local range's
   `FLAGS` updates the unseen list (read on another device).
4. New UIDs, newest first, up to 100 per check: `UID FETCH (RFC822.SIZE FLAGS)`, then
   `BODY.PEEK[]` for small ones, `BODY.PEEK[HEADER]` + `BODY.PEEK[TEXT]<0.max>` for big ones.
   Each is written as `<uid>.eml~` and renamed when complete (`fs_writer_t`).
5. `LOGOUT`. Then the Outbox: SMTP `EHLO`, STARTTLS if set, `AUTH`, `MAIL FROM`, one
   `RCPT TO` per address, `DATA` (dot-stuffed), `QUIT`. A sent message moves to Sent and, if
   set, is `APPEND`ed (`\Seen`) to the server's Sent folder (`\Sent`, else `Sent`).
   A message the server refuses stays in Outbox with the server's answer saved
   beside it, shown in the app.

Every step has a timeout (30 s without a byte ends the session). Errors are shown in words
("Wrong password or app password", "Can't reach imap.example.com", "The server's
certificate isn't trusted"...), and the last check's result is kept per account.

**When it checks:** when the app opens (if the last check is older than 2 minutes), on
"Get Mail", after Send, and every `check_min` minutes while Wi-Fi is on. While the device is
off (Phase 2): an RTC alarm wakes it, the OS starts without the screen, Wi-Fi joins, the
accounts are checked, an alert is shown if anything is new, and it goes back to sleep. Each
background check costs Wi-Fi time, so 30 minutes is the default and Off is offered.
Checks never run while USB sync is on.

**New mail:** the alert ("2 new messages from Ann, Bob") is heard or felt unless turned off here
(how: Settings ▸ Sounds) and opens Mail when tapped; the launcher's Mail icon has
an unread mark.

## Connections: `hal_net_*`

```c
int  hal_net_open(const char *host, uint16_t port, int flags); /* HAL_NET_TLS; handle or error */
int  hal_net_starttls(int h);           /* switch an open plain connection to TLS */
int  hal_net_write(int h, const void *data, int len); /* bytes taken (all, or fewer if full) */
int  hal_net_read(int h, void *buf, int cap);         /* bytes now available, 0, or error */
void hal_net_close(int h);
int  hal_net_error(int h);               /* HAL_NET_E_* after a failure */
```

Calls return at once; results come as `EVT_NET` (`HAL_NET_EV_OPEN` with OK or an error,
`HAL_NET_EV_DATA` when bytes arrive (again only after a read has emptied the buffer),
`HAL_NET_EV_SENT` when the write buffer has room, `HAL_NET_EV_CLOSED`), the same style as
`hal_wifi_*` and the expansion UART. Errors: DNS, refused, timeout, TLS handshake,
**certificate not trusted / wrong name / expired**, closed by the server.

- **Device:** lwIP `altcp_tls` on mbedTLS (Pico SDK `pico_lwip_mbedtls`, `pico_mbedtls`),
  run on the radio task, one connection, buffers and mbedTLS's heap in PSRAM (the
  handshake needs ~40–60 KB, the record buffers 16 KB in + 4 KB out). TLS 1.2 and 1.3,
  the certificate is always checked against the host name; there is no "accept anyway".
  Trusted roots: Mozilla's CA list (as published by curl, `cacert.pem`, MPL-2.0) stored
  as DER in flash (~150 KB) and looked up only when needed (mbedTLS's trusted-CA callback),
  so it costs no RAM. The clock must be right: the service asks SNTP for the time first if
  the clock was never set.
- **Simulator:** POSIX sockets + OpenSSL (system library, only in `pda-sim`; checks
  certificates the same way), so a real account can be tried from the PC. The script
  command `mail fake on` sends every connection to `sim/mail_fake.c`, an in-process IMAP
  and SMTP server with a scripted mailbox, which screenshot and unit tests use.

## The app (`apps/mail`)

Palm-like, original layout, 240 × 240 forms with anchors:

- **List:** title "Mail", account popup (when there is more than one) and folder popup
  (Inbox, Outbox, Drafts, Sent, Trash) top right. Rows: sender (bold when unread), subject,
  date or time. Buttons: **New**, **Get Mail**, and a status line ("Checked 10:42",
  "Getting 3 of 12...", or the last error). Menu: Message (New, Get Mail, Empty Trash),
  Options (Accounts..., Preferences..., About).
- **Message:** header (From, Subj, date; tap it for To, Cc and the full addresses), the
  text scrolling, attachments listed at the end, "Partial message (120 KB on the server)".
  Buttons **Done**, **Reply**, **Fwd**, **Delete**; menu Reply All, Mark Unread, Copy to Memo,
  Add Sender to Address.
- **Write:** To, Cc, Subj fields (Bcc in Details), the text field; **Send**, **Cancel**
  (asks: save as draft?), **Details** (Bcc, account to send from, signature on/off), an
  address lookup button that opens Address Book's e-mail list.
- **Accounts:** list; **New** asks the provider (the presets above, or Other) then the
  address, user name and password, with a **Test** button that signs in to both servers.
- **Preferences:** **Sync automatically over Wi-Fi** (on by default; off saves battery: mail
  comes only when you tap Get Mail) and how often (every 15 min, 30 min, 1 h, 4 h; shown
  only while it is on); **Tell me about new mail** (off by default: some people get
  hundreds of messages a day; on, an alert shows while another app is open); keep mail
  (7, 30, 90 days); download size limit (25, 50, 100, 250 KB). Both switches: user,
  2026-12-05. **With a sound or vibration** (on; 2026-12-12) shows with that alert on.
- Find searches the senders and subjects of every account's folders.
- Not in the first version (2026-12-05): the account **Test** button (Get Mail shows what
  went wrong instead), Copy to Memo, Add Sender to Address, editing the security setting
  (the port decides: 993 and 465 are TLS from the start, any other port STARTTLS; mail is
  never sent unencrypted from the app).
- Beaming a message: later.

## Memory (device)

The service and parser work in small buffers (a 2 KB line buffer, a 4 KB copy buffer)
and stream message bodies to the card; nothing holds a whole message. The reader opens the
decoded text through a 16 KB window from PSRAM (the app heap) like Reader does. mbedTLS
in PSRAM (above). Static SRAM: about 6 KB.

## Licences and services

- **mbedTLS**: Apache-2.0 (shipped with the Pico SDK). Notice needed.
- **Mozilla CA list**: MPL-2.0 data file; ship its notice and say where its source is.
- **OpenSSL** (simulator only, never in the firmware): Apache-2.0.
- No mail provider's code or SDK is used; IMAP (RFC 9051 / 3501), SMTP (RFC 5321), MIME
  (RFC 2045–2049), format=flowed (RFC 3676) are open standards. Provider names appear only
  as preset labels (**verify** that this is fine under each name's trademark rules).
