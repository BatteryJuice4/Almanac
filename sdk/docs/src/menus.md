# Menus and alerts

## Menus

Commands that aren't needed all the time go in menus. They open from the Menu button on
the silkscreen, or a tap on the title tab, just like the built-in apps' menus.

```lua
pda.menu{
  {"Record", {1, "New", "N"}, {2, "Delete..."}},
  {"Options", {10, "Preferences..."}, {11, "About Tally"}},
}
```

Each menu is a title followed by its items, `{id, label, [shortcut]}`. You can have up
to 4 menus of 10 items. Choosing an item calls `app.menu(id)`. `pda.menu(nil)` removes
them all; call `pda.menu{...}` again to change them, for example to grey out commands
that don't apply.

Conventions the built-in apps follow:

- A label ending in `...` opens a dialog or asks a question before doing anything.
- The last menu is **Options**, ending with **About** *your app*.
- Shortcut letters are shown beside the item as `/N`. Use the obvious letter (N for New)
  and don't give two items the same one.

A shortcut letter runs its item without opening the menu: write the **command stroke**
(a straight line up and to the right; "Command" shows in the writing area), then the
letter. On a keyboard, Ctrl (or Alt, or the Windows/Command key) and the letter do the same.

### The Edit menu

When a form has a text field, the system adds an **Edit** menu after the first one: Undo,
Redo, Cut, Copy, Paste, Select All, Keyboard, Symbols and Writing Help. It works on the field with the
cursor, and the app is not told (it gets `field_changed`, as for typing). Text is chosen
by dragging across it or by tapping a word twice; typing replaces the chosen text. Undo
takes back the last change, and again the one before (a run of typing counts as one, each
line its own); Redo puts them back, until something new is typed. Each field keeps its
own steps while the app runs. If your app changes a field's text itself (`pda.set`), that
field's steps are dropped the next time Undo is tried. The clipboard is shared by every app (`pda.clipboard()` reads and sets it).

If the app has its own menu called "Edit", the system adds none. A letter the app already
uses (P for Print, say) is left off the Edit menu's item.

<div class="shots">
<figure><img class="shot" src="img/edit-menu.png" alt="The Edit menu over a memo"><figcaption>The Edit menu</figcaption></figure>
<figure><img class="shot" src="img/edit-word.png" alt="A word chosen by tapping it twice"><figcaption>A word chosen</figcaption></figure>
</div>

<div class="shots">
<figure><img class="shot" src="img/tally-menu.png" alt="A menu"><figcaption>Tally's Options menu</figcaption></figure>
</div>

## Alerts

`pda.alert(title, message, buttons, kind)` shows a message and waits for the user:

```lua
pda.alert("About Tally", "Counts things.")              -- one OK button

local choice = pda.alert("Reset", "Set the count back to 0?", "Reset|Cancel", "confirm")
if choice == 1 then
  -- the first button: Reset
end
```

- `buttons` is `"OK"` (the default) or several names separated by `|`. The return value
  is the button pressed, counting from 1.
- `kind` sets the icon: `"info"` (the default), `"confirm"` for a question, `"warning"`
  when something can't be undone, `"error"` when something failed.

<div class="shots">
<figure><img class="shot" src="img/tally-reset.png" alt="A confirm alert"><figcaption>"confirm"</figcaption></figure>
<figure><img class="shot" src="img/life-about.png" alt="An info alert"><figcaption>"info"</figcaption></figure>
</div>

Put the button that does the thing first and **Cancel** last. Name buttons after what
they do ("Reset", "Delete") rather than "Yes"; people read buttons before messages.
Alerts stop everything, so keep them for things the user must decide or must know now.

## More dialogs (revision 8)

Four more dialogs wait for the user the same way:

```lua
local name = pda.prompt("Rename", "Name:", "Ada")         -- the text, or nil
local pin = pda.prompt("Lock", "PIN:", "", "password")
local age = pda.prompt("Age", "Years:", "36", "number", 4)
local i = pda.choose("Fruit", {"Apples", "Pears", "Plums"}, 1)  -- its number, or nil
pda.status("Saved.")                                      -- for 2 seconds
```

<div class="shots">
<figure><img class="shot" src="img/style-choose.png" alt="Choosing from a list"><figcaption>pda.choose</figcaption></figure>
<figure><img class="shot" src="img/style-progress.png" alt="A progress box"><figcaption>pda.progress_open</figcaption></figure>
<figure><img class="shot" src="img/style-status.png" alt="A status line"><figcaption>pda.status</figcaption></figure>
</div>

- `pda.prompt` asks for one line of text. `"password"` shows `*`s, `"number"` takes
  only a number; the last argument is the most characters it takes.
- `pda.choose` offers a list; eight rows show and the rest scroll.
- `pda.choose_find` (revision 39) is for a list too long to scroll, such as stations or
  people: the user types part of the name. It also gives you what was typed, for a button of
  your own beside Cancel, such as "New".
- `pda.status` puts a line along the bottom of the screen for a moment, then your
  `draw()` runs to paint over it. Use it for news that needs no answer ("Saved.",
  "Sent."), where an alert would be in the way.
- `pda.progress_open` shows a box with a bar and **Cancel** for work that takes a while.
  Move the bar with `pda.progress_set(percent, message)`; it returns `false` once the
  user taps Cancel, and then you stop and call `pda.progress_close()`. While the box is
  open it takes every tap. The work can run in one go, calling `progress_set` at least
  every few seconds (that also keeps the app from being stopped as not responding), or a
  step at a time from the timer, as the Styles example does:

```lua
{{#include ../../examples/styles.pda/main.lua:progress}}
```

Choosing from a long list, with a button for something new (the Noise example):

![Typing part of a name in pda.choose_find](img/find-list.png)

```lua
{{#include ../../examples/noise.pda/main.lua:find}}
```
