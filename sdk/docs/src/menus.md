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
