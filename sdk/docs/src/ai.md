# Using an AI with Almanac Studio

If you use an AI program, it can help you make your app inside Almanac Studio: read the
project, look things up in this guide, change the code and the forms, run the app, look
at the device's screen and tap it, and run your tests. You see everything it does, and
you decide about each change.

This page is about an AI program you have already. Studio also has a chat of its own, the
**AI** tab, for which a plugin brings the AI: see
[AIs for Studio's AI panel](ai-providers.md).

Studio has no AI of its own and favours none. It works with any AI program that speaks
**MCP**, the Model Context Protocol, an open standard that many AI programs use to reach
tools.

## Connecting

1. In Studio, open **File ▸ Preferences...** and tick **Let AI programs use Studio**. It
   is off until you do.
2. Press **Copy** beside the command shown there. It is Studio's own program with
   `--mcp` after it.
3. In your AI program, add an MCP server of the **stdio** kind (a program it starts on
   this computer) that runs that command. Its own help says where; many programs keep a
   settings file that looks something like this:

   ```json
   {
     "mcpServers": {
       "almanac-studio": {
         "command": "/path/to/almanac-studio",
         "args": ["--mcp"]
       }
     }
   }
   ```

4. Open your project in Studio and ask the AI about it: "What does this app do?" is a
   good first question.

The right end of Studio's status bar shows which program is connected, and the **Output**
tab lists each tool it uses. If Studio isn't running, the AI is told so, and it finds the
tools again when you start Studio.

## Deciding about changes

When the AI wants to change a file, Studio opens the **AI Changes** page with the old
lines in red and the new ones in green. Nothing is changed yet.

- **Accept** makes the change. If the file is open, **Ctrl+Z** undoes it like your
  own typing.
- **Decline** leaves the file alone. Write a few words first and the AI is told why.
- **Accept All** takes every change on the list.
- **Undo This Change** puts an accepted change back, as long as the file hasn't been
  changed since.

Your own unsaved typing is safe: a change goes in beside it, and if you changed the file
while the AI's change waited, Studio refuses the change and tells the AI to read the file
again.

When you would rather look afterwards, untick **Ask before AI programs change this
project's files**. Changes are then made at once, and listed on the same page to undo
(**View ▸ AI Changes** opens it). Studio remembers this for each project. Keep a copy of
your project, or use version control, before you let an AI work without asking.

## What it can use

| Tools | What they do |
|---|---|
| `project_info`, `list_files`, `read_file`, `search` | Read the open project |
| `guide` | Read and search this guide |
| `edit_file`, `write_file`, `changes` | Ask to change files, and see what you decided |
| `form_controls`, `form_read`, `form_edit` | Read and change the designer's forms |
| `every_screen` | See a form, or the app, on every screen |
| `problems`, `output` | The Problems list, and what the app printed |
| `run`, `stop`, `screenshot` | Run the app and look at the device |
| `tap`, `stroke`, `key`, `type_text`, `device_command` | Use the device |
| `tests`, `run_tests` | Run the app's [tests](testing.md) |

## What it can't do

- Reach anything outside the open project, or its hidden files and build output.
- Read or change the files you list in [`.aiignore`](ai-providers.md#what-is-sent-where).
- Change the code Studio writes from a form. It changes the form instead.
- Replace a test's saved pictures. It can make the first ones for a new test; after that
  only you can, in the **Tests** panel, because the pictures say what is right.
- Install to a card, publish to a store, or type in the Terminal.
- Connect from another computer.

Running a C or Rust app builds it, and a build runs the project's own build files on your
computer. Look at changes to `CMakeLists.txt`, `Cargo.toml` and `build.rs` with more care.

## What is sent where

Studio sends nothing anywhere by itself. But what the AI program reads through these tools
(your code, the device's screen) goes wherever that program sends it, which for many
means the company that runs the AI. If that matters for your project, read that program's
terms, or use one that runs on your own computer.
