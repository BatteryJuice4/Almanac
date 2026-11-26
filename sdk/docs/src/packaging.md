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

To use something from a later revision, check `pda.API_REVISION` when the app starts and
explain politely if the device is too old:

```lua
if pda.API_REVISION < 3 then
  pda.alert("Tally", "This app needs a newer Almanac system.")
  pda.exit()
  return
end
```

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
