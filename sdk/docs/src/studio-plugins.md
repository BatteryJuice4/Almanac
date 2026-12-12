# Plugins for Almanac Studio

A plugin adds something to Studio for people who make apps: a check of their files, a
converter for pictures or data, a template for a kind of app, a panel that edits a game's
levels. It is Lua that runs in Studio, not on the device, so it uses `studio.*` instead of
`pda.*`.

Studio comes with three example plugins. **File ▸ Open Example** copies one for you to
change:

| Example | Shows |
|---|---|
| Word Count | checking files as they are saved, entries in Problems, a panel, settings |
| Game Template | an app template in New Project, a command that adds files |
| Image Converter | asking for a file, a helper program in Python |
| AI on This Computer, AI Service | an AI for the [AI panel](ai-providers.md), web answers that come in parts, a key in the password store |

## Your first plugin

**File ▸ New Project ▸ A plugin for Almanac Studio** makes a folder with:

| File | |
|---|---|
| `plugin.json` | its name, version and what it may do |
| `main.lua` | its code, run when the plugin starts |
| `tests/hello.lua` | a test |
| `README.md` | what it does, for the people who use it |

`main.lua` adds one command:

```lua
studio.command{
  id = "hello",
  title = "Say Hello",
  run = function()
    studio.notify("Hello!")
  end,
}
```

Press **F5**. The plugin runs in the Studio you are working in, and its command is in the
**Plugins** menu under its name. Studio loads the plugin again each time one of its files
changes. An error is shown at its line, as for an app.

The plugin keeps running when you open another project, so open an app to try it there.
**Stop** ends it, or **Stop This Plugin** in its menu when an app is open. While it runs it
replaces an installed plugin with the same id, and it has its own settings.

When it's ready, **Project ▸ Install Plugin** copies it into Studio's plugins folder. To
give it to someone, send them the folder: they drop it on Studio's window. Or share it with
everyone: see [Sharing it](#sharing-it).

## plugin.json

```json
{
  "id": "wordcount",
  "name": "Word Count",
  "version": "1.0.0",
  "author": "Robin",
  "description": "Counts the words in an app's string files.",
  "studio_api": 1,
  "permissions": ["project.read", "problems"],
  "licence": "MIT"
}
```

The `id` is 1 to 40 small letters, digits, `-` or `_`, starting with a letter. Pick it once:
the plugin's settings are kept under it. `studio_api` is 1.

## Permissions

A plugin can always add commands and panels, keep settings, ask questions and read the open
project's name. Everything else has to be listed in `permissions`. The person turning the
plugin on sees the list and agrees to it, so ask only for what you use. Studio asks them
again if a new version wants more.

| Permission | Allows |
|---|---|
| `project.read` | reading the open project's files |
| `project.write` | changing and adding files |
| `problems` | entries in the Problems tab |
| `device` | using the simulated device |
| `build` | acting before and after Run, a build or an install |
| `net` | `https` requests |
| `net.local` | requests to programs on the same computer (`http://localhost`) |
| `ai` | being an AI in the [AI panel](ai-providers.md) |
| `helpers` | starting programs that come with the plugin |

**Project ▸ Check Package** lists calls that need a permission `plugin.json` doesn't have.

A plugin in Studio has the usual Lua libraries except `io`, `os` and `debug`. `require`
loads the plugin's own files: `require("lib.words")` is `lib/words.lua`. It may use 64 MB,
and one call may take 2 seconds. Split longer work into steps with `studio.later`, or put it
in a helper.

## Calls

Some calls answer later, through a function you give them. When they fail, the function
gets `nil` and the reason. Calls that answer at once return `nil` and the reason.

### Commands and messages

| Call | |
|---|---|
| `studio.command{id=, title=, run=, menu=, key=}` | a command in the plugin's menu, or in Studio's menu named by `menu` (`"Project"`). `key` is a shortcut such as `"Ctrl+Alt+W"`; one that is taken is left out |
| `studio.notify(text)` | a message in the status bar and the Output tab |
| `studio.log(...)`, `print(...)` | a line in the Output tab |
| `studio.later(ms, fn)` | calls `fn` once, after that many milliseconds |
| `studio.secret.set(name, value, fn)`, `studio.secret.get(name, fn)` | a key or password in the system's password store. `nil` forgets it. `fn(true)`, `fn(value)`; `nil` and the reason if it failed. No plugin gets another's |
| `studio.setting(name, default)`, `studio.set_setting(name, value)` | a text, a number, or true or false, kept between runs |
| `studio.plugin.id`, `.name`, `.version`, `studio.api` | about the plugin and Studio |

### The project

| Call | Permission | |
|---|---|---|
| `studio.project.info()` | | `{id, name, language}`, or nil when none is open. `language` is `"lua"`, `"c"`, `"rust"` or `"plugin"` |
| `studio.project.files()` | `project.read` | a list of paths, such as `"lang/en.txt"` |
| `studio.project.read(path)` | `project.read` | the text, with changes not saved yet |
| `studio.project.open(path, line)` | `project.read` | shows the file |
| `studio.project.write(path, text)` | `project.write` | changes or adds a file. In an open file it is one Undo step |
| `studio.editor.file()`, `studio.editor.selection()` | `project.read` | the file in front, and the text selected in it |
| `studio.editor.insert(text)` | `project.write` | types text in place of the selection |
| `studio.problems.set(source, list)` | `problems` | replaces this source's entries in Problems. Each is `{file=, line=, level="error", message=}`; any other level is a warning |

### The device

All of these need `device`.

| Call | |
|---|---|
| `studio.device.running()` | whether it runs |
| `studio.device.tap(x, y)`, `studio.device.key(name)` | as the user would. Keys: `power`, `app1` to `app4`, `up`, `down`, `left`, `right`, `home`, `menu`, `calc`, `find` |
| `studio.device.command(text)` | a simulator command such as `"power battery 3500"`, if it only touches the device |
| `studio.device.screen(path)` | saves the screen as a PNG file in the project (also needs `project.write`) |

### Events

`studio.on(event, fn)` calls `fn` when something happens:

| Event | Permission | `fn` gets |
|---|---|---|
| `project` | | the id of the project that was opened |
| `started`, `stopped` | | the device started or stopped |
| `opened`, `saved` | `project.read` | the file's path |
| `before_run` | `build` | |
| `after_build` | `build` | `"ok"` or `"failed"` |
| `before_install` | `build` | the card's folder |

A `before_` function can stop it by returning `false` and the reason.

### Panels

`studio.panel{id=, title=, dock=}` makes a panel at the `"bottom"`, `"left"` or `"right"`.
Its `show` takes rows of widgets:

```lua
local p = studio.panel{id = "words", title = "Words"}
p:show{
  {{kind = "label", id = "total", text = "Not counted yet."}},
  {{kind = "button", text = "Count", on = function() p:set("total", "12 words") end},
   {kind = "check", id = "all", text = "Every file", checked = true}},
}
```

A widget's `kind` is `label`, `button`, `field`, `password` (a field that hides what is typed), `text` (several lines, read only without
`on`), `check`, `list`, `choice` (these two have `items` and `chosen`), `tree` or `picture`. `p:get(id)` and
`p:set(id, value)` read and change one: a text, true or false, or the chosen row from 1. `p:open()` brings the panel to the front.

A `tree` is a list whose items can hold more. Each is a text, or a table with `text`, `items` and
`open` (whether what is in it shows). `chosen` and `on(i, text)` count every item in the order you
wrote them, those inside included:

```lua
{kind = "tree", id = "parts", on = function(i, text) end, items = {
   {text = "Screens", open = true, items = {"Main", "Options"}},
   "Icon"}}
```

A `picture` shows a `file` of the plugin's own, a `project_file` (with the permission
`project.read`), or `data`, a picture's bytes: PNG, JPEG, BMP or PBM, up to 8 MB and 4096 pixels a
side. `scale` (1 to 16) makes each pixel bigger and keeps it sharp. `on(x, y)` gets the pixel that
was clicked, counted from 0. `p:set(id, {file = "other.png"})` shows another.

### Questions, files and the web

| Call | Permission | |
|---|---|---|
| `studio.ask(text, {"Yes", "No"}, fn)` | | `fn(i, label)`; `i` is 0 if the question was closed |
| `studio.choose_file(title, "Pictures (*.png)", fn)` | | the user picks a file: `fn(name, contents)` |
| `studio.http(url, {method=, headers=, body=, timeout=, stream=}, fn)` | `net`, `net.local` | `fn(status, body)`. Up to 16 MB. `timeout`: seconds without an answer, 30 unless you say more (up to 600). `stream(part)` gets a good answer as it comes, cut anywhere; `body` is empty then. Returns the request: `r:stop()` ends it |
| `studio.json.decode(text)`, `studio.json.encode(value, pretty)` | | |

### An AI

| Call | Permission | |
|---|---|---|
| `studio.ai_provider{id=, title=, sends_to=, send=, stop=, settings=}` | `ai` | an AI for Studio's AI panel: [its own chapter](ai-providers.md#writing-one) |

## Templates and controls

A plugin can offer files without any code for them, while it is on:

| In the plugin's folder | Appears in |
|---|---|
| `templates/projects/<Name>/` | New Project. It holds a whole app, with its `manifest.json` |
| `templates/files/<name>` | the Files tab's New from Template |
| `controls/<Name>.form` | the form designer's controls. It is a form made in the designer |

Studio puts the new app's name in place of `%NAME%` in the files, and its id in place of
`%ID%`.

## Helper programs

Some work needs another language or a program that exists already. List it in `plugin.json`:

```json
"permissions": ["helpers"],
"helpers": {
  "convert": {"script": "helpers/convert.py", "interpreter": "python3"}
}
```

A compiled program has an entry for each system instead: `"linux-x86_64"`,
`"windows-x86_64"`, `"macos-arm64"`. Then:

```lua
local helper, why = studio.helper("convert")
helper:call("convert", {width = 240}, function(result, err) ... end)
helper:on("progress", function(params) ... end)  -- what it tells by itself
helper:stop()
```

Messages go over the program's standard input and output as JSON-RPC. Each has a
`Content-Length: <bytes>` line and an empty line before it. `helpers/convert.py` in Image
Converter is a complete one. What the program writes to its error output appears in the
Output tab.

A helper is an ordinary program with the user's rights, outside the plugin's limits. Use
one only when Lua can't do the work.

## Tests

A plugin's tests are Lua files in its `tests` folder. **Run ▸ Run Tests** runs them, or
without a window:

```sh
almanac-studio --run-plugin-tests wordcount/
```

Each file runs on its own, with the plugin's permissions and a pretend Studio that the test
sets up and looks at. Nothing touches your projects or the web:

```lua
test.project{files = {["lang/en.txt"] = "title = Fruit Stand"}}
test.start() -- runs main.lua
test.command("count")
test.equal(test.shown("words", "totals"), "en: 2 words")
```

A test can also `require` the plugin's own files and check their functions directly. It
fails when a check fails or when the plugin has an error.

| Call | |
|---|---|
| `test.equal(got, want, what)`, `test.ok(value, what)` | the checks. Tables are compared by what is in them |
| `test.project{id=, name=, language=, files={path = text}}` | the open project |
| `test.start()` | starts the plugin |
| `test.command(id)` | chooses a command |
| `test.event(name, text)` | tells the plugin of an event. Returns true, or false and the reason when it stops it |
| `test.file(path)` | a file's text now, or nil |
| `test.problems(source)` | what the plugin put in Problems |
| `test.editor(file, selection)` | puts a file in front. Returns the file in front and the text inserted last |
| `test.shown(panel, widget)` | what a widget shows |
| `test.use(panel, widget, value)` | uses one: taps a button (by its id, or its text if it has none), types, ticks or chooses; a picture is clicked at `{x, y}` |
| `test.question()`, `test.answer(i)` | the question the plugin asks; answers it with button `i` (0 closes it) |
| `test.choose_file(name, contents)` | picks a file; without a name, none |
| `test.web(url, status, body)` | what that address answers |
| `test.requests()` | what the plugin asked the web for: `{url=, method=, headers=, body=}` each |
| `test.secret(name, value)` | puts a key in the pretend password store. Returns the one that is there |
| `test.ai(id)`, `test.ai(id, request)` | the plugin's AI as the panel has it (`title`, `sends_to`, `models`, `status`); sends it a request |
| `test.ai_said()` | what it answered: `{type = "text", text = ...}`, `tool_call`, `kept`, `usage`, `done`, `failed` (with `message`) |
| `test.device(running)` | sets whether the device runs. Returns what it was told: `"tap 10 20"`, `"key home"` |
| `test.output()` | the lines the plugin printed, logged and notified |
| `test.wait(ms, until)` | lets timers, web answers and helpers come. With a function, until it returns true; then `wait` returns true, or false when the time is over |

Timers, web answers and helpers only go on inside `test.wait`. Helper programs really run.

## Sharing it

**Project ▸ Publish to Store...** puts the plugin in an Almanac store. You need an account on
the store's website and a token from it. The store shows `description` from `plugin.json`, the
plugin's `README.md`, its `icon.png` (24 x 24 looks right), its permissions and its licence, so
fill those in first. Hidden files and the `tests` folder stay out.

- The first account to publish an `id` owns it, and an app may not have the same one.
- Each new version needs a higher `version`. Write what changed under **What's new**.
- A plugin with helper programs is marked as one that Studio can't hold back.

People find it under **Plugins ▸ Manage Plugins... ▸ Browse**, after adding the store's address
with **Stores...**. Studio offers them your new versions there. When a new version asks for more
permissions, it waits until they agree.
