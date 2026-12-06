# QR codes

What the Almanac does with a scanned code (camera module, `docs/modules.md` §1), and our
own `ALMANAC:` format for what the standard formats don't cover. Decided with the user
2026-12-05 (`docs/decisions.md`): standard formats first, the `ALMANAC:` header for
built-in **and** installed apps (`pda.h` revision 5); installing apps from a code comes
later, with the app store.

The camera module decodes the picture itself and sends the PDA only the text (design A).
Everything below starts from that text, so it is the same for a code typed in, beamed or
read some other way later.

## Safety rules

A code is untrusted input, often from a stranger's poster.

- **Nothing happens without a confirmation** that says what will happen ("Join HomeNet?",
  "Add Ada Lovelace to Address?"). No joining, adding, saving or opening on its own.
- Passwords are never shown (a Wi-Fi code shows the network name and the security type).
- Text is limited before any parser sees it: one code ≤ 4,096 bytes, a joined multi-part
  code ≤ 16,384 bytes; bytes that aren't valid UTF-8 are shown as `?`.
- Parsers are the same code the apps use for their files (`.vcf`, `.ics`, to-do JSON),
  with the same unit tests, plus tests for hostile input.
- Links are shown, never followed (there is no browser).

## Which app a code opens

The kind is recognised from the content (`os/qr.c`, `qr_classify()`):

| The code starts with | Kind | Offered |
|---|---|---|
| `WIFI:` | Wi-Fi network (the format phones and routers use) | **Join** (Settings ▸ Wi-Fi), remembered with the other networks |
| `BEGIN:VCARD` | contact | **Add to Address** |
| `MECARD:` | contact (the short format) | **Add to Address** (turned into a vCard) |
| `BEGIN:VCALENDAR` / `BEGIN:VEVENT` | event | **Add to Date Book** |
| `BEGIN:VCALENDAR` with `VTODO` / `BEGIN:VTODO` | to-do | **Add to To Do** |
| `http://`, `https://` | link | **Save as Memo** |
| `tel:`, `mailto:`, `SMSTO:`, `geo:` | contact detail or place | **Save as Memo**; a number or address also **Add to Address** |
| `ALMANAC:` | our format (below) | the app it names |
| anything else | text | **Save as Memo** |

Matching is case-insensitive for the prefixes. Every kind also offers **Save as Memo**
(the raw text) and **Cancel**.

### `WIFI:` (the de facto standard)

`WIFI:T:WPA;S:HomeNet;P:secret;H:false;;` — fields in any order: `T` security (`WPA`,
`WEP`, `nopass`, `SAE`; missing = open), `S` network name, `P` password, `H` hidden
(`true`). `\` escapes `;`, `,`, `:`, `"` and `\` in values. A name in double quotes
that looks like hex is read as written. WEP is refused (the radio does not offer it).

### `MECARD:`

`MECARD:N:Lovelace,Ada;TEL:+441234;EMAIL:ada@example.org;ADR:...;URL:...;NOTE:...;;` —
`N` is "last,first"; the same escapes as `WIFI:`. Turned into a vCard 3.0 and stored like
any contact.

## The `ALMANAC:` format, version 1

For records and data the standards don't cover, and for codes meant for an installed app.
Almanac Desktop and the phone page can show these codes later ("Send to Almanac"), which
makes the camera another way to move one record.

```
ALMANAC:1;OPEN=memo;TITLE=Packing list
Socks
Charger
```

- **Header line:** `ALMANAC:` then the version (`1`), then `;KEY=VALUE` fields, up to the
  first line break (`\n`, or `\r\n`). Keys are upper-case ASCII letters and digits.
  Values escape `;`, `\` and a line break as `\;`, `\\` and `\n`. Unknown keys are
  ignored, so later versions can add some.
- **Body:** everything after the header line, UTF-8, as written (may be empty).
- **Version:** a higher number than the Almanac knows: "This code is for a newer
  Almanac." (nothing else is done).

### Fields

| Key | Meaning |
|---|---|
| `OPEN` | Which app: a built-in name (table below) or an installed app's id (`com.example.recipes`). Required |
| `KIND` | What the body is, for apps that take more than one kind (`recipe`, `score`...). Optional for built-in apps |
| `TITLE` | A short name shown in the confirmation, and a memo's title |
| `PART`, `ID` | Multi-part data: `PART=2/5;ID=k7Qx` (below) |
| `APP`, `VER`, `SHA256`, `URL` | **Reserved** for installing apps from a link (later; `docs/modules.md`) |

### Built-in targets

The body is the same text the app's files use, so there is no new record format.

| `OPEN=` | Body | Offered |
|---|---|---|
| `memo` | Markdown (a memo's `.md` file). `TITLE` becomes its first line `# ...` if the body has no heading | Save as Memo |
| `todo` | One to-do as a JSON object, the same keys as `todo.json`'s items (`text`, `priority`, `due`, `done`); or plain text, one to-do per line | Add to To Do |
| `address` | a vCard | Add to Address |
| `datebook` | an iCalendar `VEVENT` (with or without `VCALENDAR` around it) | Add to Date Book |
| `expense` | one line of `expenses.csv` | Add to Expenses |

A record that fails to parse is offered as a memo instead, with a note saying why.

### Installed apps (`pda.h` revision 5)

An app says in its `manifest.json` which `KIND`s it takes:

```json
{"name": "Recipes", "version": "1.0", "api": 1, "qr": ["recipe"]}
```

`"qr": ["*"]` takes any kind (and codes without `KIND`). For a code with `OPEN=<its id>`
and an accepted kind, the confirmation reads "Open in Recipes?"; the app is then started
and reads the code with:

```c
/* The code this app was opened with (docs/qr.md): its body into out (cap bytes, NUL
 * added). Returns the body's length, or -1 if the app was not opened with a code. */
int pda_qr_body(char *out, int cap);
/* A header field of that code ("KIND", "TITLE", ... or an app's own key), or -1. */
int pda_qr_field(const char *key, char *out, int cap);
```

Lua: `pda.qr_body()` and `pda.qr_field(key)` return a string or `nil`. The code stays
readable until the app ends. A code for an app that isn't installed: "This code is for
Recipes (com.example.recipes), which is not installed." An installed app that doesn't
accept the kind: "Recipes cannot open this code." Apps never see codes meant for others.

### Several codes for bigger data (`PART`)

A small camera reads a few hundred bytes to about 1 KB per code reliably. Bigger data is
split, and the sender shows the codes in turn (or as a grid):

```
ALMANAC:1;OPEN=memo;TITLE=Notes;PART=1/3;ID=k7Qx
...first third...
```

- `ID`: 1 to 8 letters or digits, the same on every part; `PART=i/n` with 1 ≤ i ≤ n ≤ 16.
- Every part has the full header (only `PART` changes); the bodies are joined in order,
  exactly (no separator added).
- The Camera app's Scan mode collects parts ("2 of 3 read"), in any order, and acts when
  all are in. Parts are forgotten when scanning stops or a part with another `ID` arrives.
- Joined bodies are limited to 16,384 bytes.

## Where it lives

- `os/qr.c`: classifying, the `WIFI:` / `MECARD:` / `ALMANAC:` parsers, joining parts.
- The confirmation and the actions: a system screen used by the Camera app's Scan mode
  (and later a **Scan...** menu item in Address, Date Book, Wi-Fi...).
- `pda_qr_body()` / `pda_qr_field()`: `os/pda_api.c`, the Lua bindings, `sdk/README.md`.

## Tests

`tests/unit/test_qr.c`: every kind, escapes, hostile input (very long fields, missing
terminators, bad versions, mixed `ID`s, too many parts); screenshot tests of each
confirmation in the Camera app's test.
