# The flip phone

A cellular flip phone running Almanac: the second kind of device in `docs/devices.md`. The user
chose its layout on 2026-12-19, and it exists in the simulator only (`pda-sim --device phone`).
There is no schematic, no parts list and no chosen chip.

## The user's choices (2026-12-19)

| | |
|---|---|
| Main screen | 2.8", 240 × 320, portrait (pixels about 0.18 mm), usually color. Large text is the default |
| Touch | None. Everything works with the keys |
| Keys | 0-9, * and #; two soft keys named on the screen; a 4-way pad with OK in the middle; Call; End/Power; Back; volume on the side; three shortcut keys (Messages, Date Book and Now Playing; Settings ▸ Buttons changes them). No Home or Menu key |
| Lid screen | About 1.3", black and white: the time, what came in, later who is calling |

## The screen

From the top: the status line (16 rows), the app area (240 × 284) and the soft keys' names (20 rows).
Row 0 is still the app area's first row in all code: the framebuffer keeps the status line as its
*last* 16 rows and puts it at the top when it sends the picture (`row_at()` in `ui/fb.c`).

- **Status line** (`ui/phonebar.c`): signal, Wi-Fi, Do Not Disturb and the launcher's title-row
  icons at the left; how letters are typed, the battery and the time at the right.
- **Soft keys**: forms name them by themselves (`ui_form_soft_names()`): Menu or the default button
  at the left, Select in the middle, the form's Cancel, Done, Close or Back at the right. A dialog
  that is not a form sets them with `ui_soft_set()`, and the launcher with `ui_phonebar_set_names()`.
  A short message's action (Undo) takes the left one while it shows.

## The keys

`os/keypad.c` stands between the keys and the apps. It turns the raw keys into events apps know:

| Key | Does |
|---|---|
| Arrows | Move the ring to the nearest control that way; inside lists, tables and text, move there |
| OK | Return: works the control with the ring. Held: the row's or icon's menu (the pen held still) |
| Left soft key | Menu, or the default button where a form has no menu |
| Right soft key | The form's way out; an app without one closes |
| Back | In text, rubs out; with nothing left to rub out, the same as the right soft key |
| End | The launcher. Held 1.2 s: turns the phone off |
| Call | Address Book, until there are voice calls |
| 0-9 in text | The letters on the key in turn (the next key, or 1 s, accepts one). Held: the digit |
| # in text | abc, Abc, ABC, 123 in turn. A sentence starts with a capital by itself |
| * in text | Symbols |
| * held | The pointer: arrows move it, OK is the pen. For anything the keys can't reach yet |
| Volume | `voice.volume`, also while the phone is closed |

In the launcher the arrows move over the icons, letters find an app, and the soft keys are Menu
and Find. Apps with no use without a pen set `OS_APP_NEEDS_PEN` and are not offered (Sketch Pad).

## The lid

Closing the phone (`KEY_LID` down) turns the main screen off, but the OS keeps running (it dozes, as
it does while recording a track), so texts and mail arrive. `os/lid.c` draws the small screen each
minute and when something on it changes. Opening wakes the phone; the side keys don't.

## In the simulator

`pda-sim --device phone` draws the whole phone; its keys can be clicked. On the PC's keyboard: the
arrows, Return (OK), Backspace (Back), F1 and F2 (soft keys), F3 (Call), F4 (End), F6-F8
(shortcuts), Page Up/Down (volume), 0-9, `S` or `*`, `D` or `#`, and `L` to close and open it.

Scripts: `key soft1 soft2 ok call end back volup voldown 0`..`9 star hash`, `lid close|open`,
`checklid NAME` (like `check`, for the lid screen) and `bodyshot FILE` (the whole phone). A screen
test for the phone has `# device: phone` in its first three lines (`tests/ui/flip.txt`).

## Porting

A device says it has these keys with `PDA_KEYPAD_PHONE` in its `pins.h`. Nothing drives a real
keypad's extra keys or a lid screen yet (`hal_lid_*` in `port/common/hal_common.c` say there is none).

## Left to do

- Each built-in app gone through with keys only, then the card apps.
- Predictive T9 from the word lists; Greek, Cyrillic and kana on the number keys.
- Voice calls (`docs/devices.md`): they need their own decisions first.
- Hints that say "Tap ..." reworded for keys.
- The parts: chip, modem, main and lid screens, lid switch. Standby current with the modem on and
  the lid screen showing sets the battery life, and has not been measured or estimated.
