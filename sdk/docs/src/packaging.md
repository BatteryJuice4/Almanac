# Packaging and installing

## The package

An app is a folder named `<id>.pda`:

```
tally.pda/
  main.lua        the app (required)
  manifest.json   its name, version and API (required)
  icon.pbm        launcher icon (optional)
  levels.lua ...  modules for require(), other read-only files
```

The **id** is 1 to 24 characters of `a-z`, `0-9`, `-` and `_`. It names the app's data
folder too, so don't change it once people use your app. Folders inside a package can go
three levels deep.

## manifest.json

```json
{{#include ../../examples/tally.pda/manifest.json}}
```

| Key | |
|---|---|
| `name` | Shown under the icon. Keep it short: about 8 characters fit. |
| `version` | Your app's version, for people to read. |
| `api` | Required. The API version the app needs (1). Devices with an older API don't list the app. |
| `author` | You. |
| `categories` | Where the launcher files it: up to 4 names, best first. Use the standard names where one fits: `Organizer`, `Utilities`, `Communication`, `Reading`, `Creative`, `Games`, `System`. The user can still move it. |
| `screen` | `"any"` if the app lays itself out from `pda.screen()` and can use a bigger screen ([Drawing](drawing.md#other-screen-sizes)). |
| `qr` | Revision 5: the kinds of scanned code the app opens, e.g. `["recipe"]` (up to 4; `"*"` for any). See [Opened by a scanned code](#opened-by-a-scanned-code-revision-5). |
| `background` | Revision 44: `true` if the app asks to run while the device is off ([The app's life](app-life.md#reminders-and-work-while-off)). |
| `opens` | Revision 45: links and files the app opens, e.g. `["postcard:", ".card"]` (up to 8; [The app's life](app-life.md#opening-things-in-other-apps)). |
| `receives` | Revision 45: `["text"]` to be offered in Send To. |
| `bluetooth` | Revision 50: `true` if the app talks to Bluetooth LE devices ([The app's life](app-life.md#bluetooth-devices)). |
| `sync` | Files in the app's folder that Almanac Desktop keeps in step with the PC, e.g. `["*.md", "notes/*.txt"]` (`*` and `?`; `*` stays within a folder). Both copies are kept when both sides changed a file. The device itself ignores this key. |

To use something from a later revision, check `pda.API_REVISION` when the app starts and
explain politely if the device is too old:

```lua
if pda.API_REVISION < 3 then
  pda.alert("Tally", "This app needs a newer Almanac system.")
  pda.exit()
  return
end
```

## Opened by a scanned code (revision 5)

With the camera module, the Camera app's Scan reads QR codes. A code meant for your app
is an `ALMANAC:` code (the format is in `docs/qr.md` in the Almanac repository): a header
line naming your app's id and a kind, then any text you like.

```
ALMANAC:1;OPEN=recipes;KIND=recipe;TITLE=Leek soup;X-SERVES=4
Leeks
Potatoes
Stock
```

If your manifest has `"qr": ["recipe"]`, the device asks the user first, then starts
your app with the code. Read it with `pda.qr_body()` (the text after the header line, or
nil when the app was opened normally) and `pda.qr_field(key)` (`"KIND"`, `"TITLE"`, or
your own `X-` keys):

```lua
function app.draw()
  local body = pda.qr_body()
  if not body then
    pda.text(8, 40, "Opened without a code.")
    return
  end
  pda.text(8, 24, pda.qr_field("TITLE") or "(no title)", "bold")
  pda.text(8, 44, "Serves: " .. (pda.qr_field("X-SERVES") or "?"))
end
```

<div class="shots">
<figure><img class="shot" src="img/qr-ask.png" alt="The Scan dialog asking to open a code in Recipes"><figcaption>The question first</figcaption></figure>
<figure><img class="shot" src="img/qr-open.png" alt="Recipes showing the scanned recipe"><figcaption>Then the app, with the code</figcaption></figure>
</div>

The code stays readable until your app stops. Treat it like any text from a stranger:
check lengths and values before using them. Your app never sees codes meant for other
apps.

## The icon

`icon.pbm` is a 1-bit [PBM](https://netpbm.sourceforge.net/doc/pbm.html) image, up to
32 × 32 pixels (24 × 24 to 32 × 32 looks right), 1 for ink. Plain (`P1`, text) and raw
(`P4`) both work. The file must be under 1,200 bytes; in a plain 32 × 32 file, write each
row's digits without spaces, as `tiles.pda/icon.pbm` does. Most image editors (GIMP, for
one) export PBM. Without an icon the launcher shows a generic one.

## Installing on a device

1. Plug the Almanac into a computer with USB and choose to sync. The memory card appears
   as a drive. (Or put the card in a card reader.)
2. Copy your `tally.pda` folder into `PDA/apps/` on the card.
3. Eject the drive. The app appears in the launcher.

To update an app, replace its folder. Its data (in `PDA/appdata/<id>/`) stays. To
remove one, use **App ▸ Delete App...** in the launcher's menu; that deletes its data
too.

### One-file packages

A package can also travel as **one file**: the folder's files in a ZIP, named
`<id>.pda` or `<id>.<version>.pda` (`tally.1.0.pda`). Make one with
`tools/mkpda.py tally.pda` (it checks the device's rules and writes
`build/pkg/tally.1.0.pda`). Copied into `PDA/apps/`, the file is installed the next time
the launcher looks at the card, replacing an installed copy, and the file is removed. A
file that isn't a good package is renamed `<name>.failed`. The rules: the files at the
ZIP's root (or all inside one `<something>.pda/` folder), `manifest.json` among them, no
name starting with `.`, at most 4 folders deep, 256 files and 4 MB unpacked. This is the
form the app store will use (`docs/store.md` in the OS repository). Before publishing,
Almanac Studio's **Project ▸ Preview Store Page** shows the app in the simulated device's
own Store, listed and with its page, from the same notes and "what's new" files Publish
sends ([Almanac Studio](studio.md)).

An installed app can also go from one Almanac to another: hold its icon in the launcher
and choose **Beam...**. Everything in its folder is sent (up to 256 KB, files whose names
start with `.` left out); its data never is. The other Almanac asks before installing it,
shows both versions if it already has the app, and keeps that app's data. Keep a
package's folder to what the app needs, and its `version` up to date, so the question
makes sense.

## Installing in the simulator

Copy the folder into `sim-data/sd/PDA/apps/` and start the simulator, with `--app <id>`
to open it directly. In a test script:

```
copydir sdk/examples/tally.pda /sd/PDA/apps/tally.pda
usb connect
usb eject
app tally
```

## Sharing

A package is just a folder: zip it and share it however you like. The desktop app,
Almanac Desktop, can install packages onto a card too.

## Will it keep working?

Yes: within version 1 of the API things are only ever added, so an app made today runs on every
later Almanac without changes. Something replaced by a better way is marked deprecated but goes
on working. Only a version 2 could take anything away, announced a year ahead and with version 1
apps still running for at least two years after; none is planned. Every system is checked by
starting all the SDK's examples and the Apps collection before it is published. The full
promise is in the system's `docs/compatibility.md`.

What can differ between devices is the hardware: a speaker, a camera or a bigger screen may be
missing or there. Check with `pda.feature()` and `pda.screen()`, and handle the "not here"
answers.

## Which licence?

Yours to choose. Almanac itself is under the GNU GPL, but an added permission
(`EXCEPTIONS.md` in its repository) lets apps made with this SDK have any licence, also closed or
paid, even when they started from a template or an example. A changed version of one of
Almanac's own apps stays under the GPL.
