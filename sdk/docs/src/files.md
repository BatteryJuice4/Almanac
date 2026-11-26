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
open elsewhere.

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
