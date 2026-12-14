# The Settings app

One list in groups. Each row shows what it is set to now, and a tap opens its page or, for a single
choice, asks at once. Chosen by the user on 2026-12-13 out of three drawn designs.

| | |
|---|---|
| ![The list](img/settings/a-list.png) | ![Finding a setting](img/settings/a-find.png) |

(These are the drawings the choice was made from; `tests/ui/ref/settings_*.png` show the app as it is.)

## How it works

- **The list** is the table `k_rows[]` in `firmware/apps/settings/settings.c`: a group's name, or an
  icon, a name, a function that writes the value, the page, and other words people may look for.
- **Settings inside a page** are the lines of `k_subs[]`, for the search only.
- **The line at the top** searches both, and the settings of card apps (their manifests' `"settings"`),
  without regard to case or accents. The **Find button** does the same for three letters or more; with
  fewer, nearly every setting would match and bury the user's records.
- **Pages** are small apps hidden from the launcher. Done goes back to the list where it was. The small
  ones are in `set_pages.c`, Power in `set_power.c`, the others in their own folders.
- **Icons** are drawn in `assets/icons/settings.txt` (`tools/iconconv.py --settings --png` shows them).

To add a setting: give it a place on a page, then a line in `k_subs[]` with the words people would look
for. A new page also needs a row in `k_rows[]`, its app in `apps/apps.c`, and, if it can be put back as
it came, a line in `k_resets[]`.

## The pages that came with it

| Page | What it does | Kept as |
|---|---|---|
| Display | Mono or Color (on a color screen), large text | `display.color`, `display.large_text` |
| Date and Time | 12 or 24 hours, four ways to write a date, the week's first day, Set Clock | `clock.h24`, `clock.date`, `clock.week` |
| Power | The battery over two weeks, about how long it will last, Auto-off, what may wake it while off | `power.auto_off` and each service's own |
| Buttons | Any app on each of the four app buttons | `key.app1` to `key.app4` (an app's name) |
| About | Version, space on the card and inside, battery, license | |
| Reset | One page, or all of them, as they came. Records, time zone, languages, networks, paired devices and the password stay | |

- **"About 11 days left"** comes from the power history (`powerlog_hours_left`): what was used over the
  hours on battery, charging left out. It says nothing until there are 12 hours and 3 % to go by.
- **Dates** go through `os/dt.h` everywhere, so the style reaches every built-in app. Months start on the
  chosen day. The **week strip** control keeps Sunday first: card apps mark its days by place.
- **Card apps** follow it through `pda_format_time` and `pda_time_style` (revision 40; Lua `pda.format`).

## Kept for another device: switches and an icon grid

The user liked this one too (option C, 2026-12-13), for a device where it would look and work better.

![Switches and icons](img/settings/c-switches.png)

The things people turn on and off sit at the top as big switches (Wi-Fi, Bluetooth, quiet, the light),
and everything else is a grid of icons, as in the launcher.

- **Where it would fit:** a color screen, or one with a taller app area than 240 pixels. Finger-sized
  switches suit a touch screen without a stylus.
- **Why not here:** on 240 × 240 black and white the grid shows no values, so each has to be opened to
  see what it is set to, and twelve icons fill the screen.
- **What is ready for it:** `k_rows[]` already has the icon, the name, the value and what a tap does. Only
  the drawing and the switches would be new; the pages and the search stay.
