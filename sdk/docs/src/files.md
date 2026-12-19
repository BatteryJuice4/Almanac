# Files and data

## Your app's folder

Every app has a private folder for its files, on the memory card at
`PDA/appdata/<id>/`. Your app can only see its own folder, and the folder goes when the
app is deleted.

| Call | |
|---|---|
| `pda.read(name)` | The file's contents as a string, or `nil` and a message. |
| `pda.write(name, data)` | Writes the whole file (up to 1 MB); `true`, or `nil` and a message. |
| `pda.delete(name)` | Removes it; `true`, or `nil` and a message. |
| `pda.files()` | A list of the names in your folder. |

Names are up to 31 characters of letters, digits, `.`, `-` and `_`, with no folders.

Writes are **power-safe**: if the battery dies part way, the file holds either the old
contents or the new, never half of each.

## When to save

Save in `stop()`, which runs whenever the user leaves your app, including when the device
turns off. If losing a change would really hurt (a long note, say), also save as you go.

```lua
function app.stop()
  pda.write("tally.txt", count .. " " .. pda.get(ID_WHAT))
end
```

## Reading safely

Assume a file may be missing (the first run) or damaged (an old version of your app, a
card from somewhere else). Check what you read and fall back to defaults; an app that
stops because of a bad file can't be opened again until the file is fixed.

```lua
local saved = pda.read("tally.txt")
if saved then
  local n = saved:match("^(%-?%d+)")
  count = tonumber(n) or 0
end
```

## Formats

Strings are bytes, so any format works. Some suggestions:

- A few numbers: plain text, as Tally does.
- Settings or a small record: lines of `key=value`.
- A list of records: one line each, fields separated by tabs, or CSV if people may open
  it in a spreadsheet.

The user can see these files: the device shows the memory card as a drive when it's
plugged into a computer. Plain text formats make your data easy to back up and to
open elsewhere. To have Almanac Desktop keep some of them in step with a copy on the
PC, so people can edit them there too, name them in the manifest: `"sync": ["*.md"]`
([Packaging](packaging.md#manifestjson)). If a file was changed on both sides, Desktop
keeps both; the PC's copy gets `-pc` in its name.

## Settings

If your app has choices the user sets once and rarely changes, describe them in the
manifest instead of building a form: Settings ▸ App Settings then lists your app and draws its
page, without starting it, and you read the values with `pda.setting()`. This is Greeter
(`sdk/examples/greeter.pda`):

```json
{{#include ../../examples/greeter.pda/manifest.json}}
```

```lua
{{#include ../../examples/greeter.pda/main.lua:greet}}
```

A choice gives back two things, its number (from 1) and its name. You can keep a copy of
the page in your own menu; `pda.settings_page()` opens it and says whether anything
changed:

```lua
{{#include ../../examples/greeter.pda/main.lua:menu}}
```

<div class="shots">
<figure><img class="shot" src="img/settings-apps.png" alt="Settings, App Settings"><figcaption>Settings ▸ App Settings</figcaption></figure>
<figure><img class="shot" src="img/settings-page.png" alt="Greeter's page"><figcaption>Greeter's page, from its manifest</figcaption></figure>
<figure><img class="shot" src="img/settings-greeter.png" alt="Greeter using the values"><figcaption>The app reads the values</figcaption></figure>
</div>

The item types and their limits are in the API reference (`sdk/README.md`, manifest).
Values are saved in your folder as `settings.json`; delete it to go back to the defaults.

## Other apps' data

Your app can't open other apps' files, but it can ask the system for a summary of them,
read-only: today's events (`pda.agenda`), the to-dos that are due (`pda.todos`), unread
counts (`pda.unread`), Weather's last forecast (`pda.forecast`), the battery and power
history (`pda.power_history`, `pda.power_source`) and the home city (`pda.home`). Private
records are left out unless the user has Security showing them. Each call reads when you
make it, so call it when your screen opens (and again on `redraw` if you show the time),
not in a loop:

```lua
for _, e in ipairs(pda.agenda(1)) do
  local d = pda.date(e.start)
  print(e.all_day and "all day" or string.format("%02d:%02d", d.hour, d.min), e.title)
end
```

The fields of each are in the API reference.

## Saving for other apps

The other way, your app can hand the user a copy for another app (revision 30).
`pda.save_document("book", title, text)` saves `text` as a new Markdown file in the
card's `PDA/books/`, where Reader lists it; `".txt"` as a fourth argument saves plain
text. The file is named from `title` (characters a file name can't hold become `-`), and
a name that is taken gets " 2", " 3"... added: nothing of the user's is ever replaced.
It returns the file name, or nil and why (`"no card"`, `"storage full"`...). Fetch saves
the page it shows:

```lua
{{#include ../../examples/fetch.pda/main.lua:save}}
```

Only save when the user asks: the file is theirs from then on, and stays when your app is
deleted.

## The calendar, contacts, to-dos and expenses

An app that syncs with a server or another program can read and change the built-in
apps' records (revision 31). Add `"records": true` to the manifest; the user is asked
once whether your app may "read and change your calendar, contacts, to-dos and expenses",
and can change the answer in its Info.

`pda.records("event")` (or `"contact"`, `"todo"`) lists every record: its `id` (the
iCalendar or vCard UID, the to-do's `"id"`), `changed` (UTC seconds, 0 if not known)
and `sum`, a checksum that changes whenever the record changes, on the device or on a
computer: keep the sums from your last sync to see what changed since. `pda.record(kind,
id)` gives a record as text in its own file's format (an iCalendar object, a vCard, a
to-do's JSON), `pda.put_record(kind, text)` adds it or replaces the one with the same ID,
and `pda.delete_record(kind, id)` deletes it. Lines the device doesn't use (attendees,
photos, `X-` lines) are kept when a record is replaced.

A private record whose `locked` is true can't be read, changed or deleted while private
records are hidden (Security): skip it rather than treating it as gone.

From revision 63 the kind `"expense"` gives Expenses' records, for a budget: each is one
line of `expenses.csv`, `id,date,category,amount,payment,vendor,note`, such as
`3f9a0c21d4e8b765,2026-11-19,Meals,12.50,Card,Corner Cafe,Lunch` (CSV quoting; a negative
amount is a refund). To add one, leave its ID out: `pda.put_record("expense",
",2026-12-09,Meals,4.50,Cash,Corner Cafe,Tea")` returns the new ID. Expenses have no
change times and are never private. To read them all, `pda.read_records("expense")` gives
every record's text in one call, rather than a `pda.record` for each.

## Maps, books and GPS tracks

Some card folders hold files your app may read but not change (revision 32): maps made
on a computer (`PDA/maps/`), books (`PDA/books/`) and the GPS app's tracks
(`PDA/tracks/`, GPX files). `pda.documents("map")` lists a folder's files,
`pda.document_size(kind, name)` gives a file's size, and `pda.read_document(kind, name,
offset, length)` reads part of it: a map can be far bigger than an app's memory, so read
only what you need. Tracks show where the user has been: add `"tracks": true` to the
manifest, and the user is asked once.

Your own big files can be read in parts too: `pda.read(name, offset, length)`.

## Files in your package

Files you ship in the package (other Lua modules, data tables) are read-only and reached
through `require`: `require("levels")` runs `levels.lua` from your package and returns
what it returns. Put data in a module that returns a table:

```lua
-- levels.lua
return {
  {name = "Easy", size = 3},
  {name = "Hard", size = 5},
}
```

## Keeping secrets

An app that stores passwords or private notes can encrypt them with the system's
cryptography (revision 21). Keep a random salt beside the data, make the key from the
user's password, and seal each save with a fresh random IV:

```lua
local salt = pda.random_bytes(16)            -- once, kept with the data (pda.hex for text)
local key = pda.pbkdf2(password, salt, 20000)
pda.write("vault.bin", salt .. pda.encrypt(key, text, "vault v1"))

local data = pda.read("vault.bin")
local text, err = pda.decrypt(pda.pbkdf2(password, data:sub(1, 16), 20000), data:sub(17),
                              "vault v1")
if not text then pda.alert("Vault", "Wrong password") end
```

`pda.decrypt` refuses a box that was changed, or opened with the wrong key, so the wrong
password needs no separate check. The iteration count is the price of each guess for
someone who copies the file: as high as the user will wait for, measured on the device.
Never reuse an IV with the same key in C (`pda.encrypt` makes a new one each time).

### Without a password

For a sign-in your app saves (a token, a server's password), `pda.app_key()` (revision 64) gives a
key with nothing to type:

```lua
pda.write("token.bin", pda.encrypt(pda.app_key(), token, "token"))

local box = pda.read("token.bin")
local token = box and pda.decrypt(pda.app_key(), box, "token")
if not token then sign_in() end              -- another device, or its memory was erased
```

The key is the same each time your app asks on this device, and different for every other app and
device. It is made from a secret in the internal memory, so a card that is lost, copied or backed up
gives nothing away. It does not stop somebody who holds the whole device: for that, mix in a password
of the user's: `pda.pbkdf2(password, pda.app_key(), 20000)`.

## Found by the Find button

The Find button on the silkscreen searches memos, contacts and events, and your app's files too, if
the manifest says which (revision 41):

```json
"find": ["log.txt", "*.md"]
```

Up to four names of text files in your app's folder, `*` standing for any characters. The system reads
them itself, so your app isn't started and needs no code to be searched. Every line with the text is a
match. A Markdown file counts as one page: it is listed once, under its date if it is called something
like `2026-12-14.md`, or under its `# heading`.

![Matches in a card app, after the built-in apps'](img/find-apps.png)

When one is tapped your app starts, and `pda.find_target()` says what to show: the file, where the match
is in it, and the text that was looked for. Opened any other way, it returns nil.

```lua
{{#include ../../examples/logbook.pda/main.lua:find}}
```

Leave out files that should stay out of sight, such as anything encrypted or only meant for the app.
