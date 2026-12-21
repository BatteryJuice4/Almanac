# Devices that might run Almanac

A list of the devices (and kinds of devices) that could run this OS one day, started by the user
on 2026-12-18. Each is "someday": none has a date, and the handheld comes first. The list says what
each one is, how far the OS already supports it, and what would still have to be built, so that
work done now does not close the door on any of them.

How a new device is made is in `docs/porting.md` (chip, parts and device layers; `tools/device.py
new`); what a device can do reaches apps as features (`part_*`, `pda_feature()`, the manifest's
`"uses"`). Nothing new may count on one screen size or one set of buttons (CLAUDE.md, item 13).

| Device | Screen | Input | Status |
|---|---|---|---|
| **Almanac** (the handheld) | 4.4" 240 × 320, black and white | stylus, writing area, 9 buttons | Rev 0 / Rev 1 being designed |
| **Tablet** | larger (around 6"–8") | stylus, writing area, buttons | someday; mostly a new panel |
| **Flip phone** | 2.8" 240 × 320, and a small lid screen | number keys, soft keys, 4-way pad; no touch | someday; layout and voice calls in the simulator (`docs/phone.md`) |

## The handheld (now)

The device this repo is built for: CLAUDE.md §2. Rev 0 is the Pico Plus 2 W carrier board, Rev 1
the full board; the final chip is still open (CLAUDE.md §8 item 4).

## Tablet (someday)

The same device with a bigger screen (user: "should be simple enough, when the time comes, since it
would just have a larger screen").

**Already there:**
- The screen size is read at run time (`hal_lcd_info()`, `ui_fb_width()`, `pda_screen()`); forms are
  laid out with anchors (`UI_A_FILL`, `UI_A_BOTTOM`...), checked on a 336 × 336 app area with
  `--panel ls032` and any size with `--panel WxH` (`docs/display.md`).
- The silkscreen's tall layout (buttons in a row above a bigger writing box) for taller panels.
- Two-sided screens (`PDA_CTL_SPLIT`, revision 27) show both sides at once from 320 pixels wide;
  Settings' option C (switches and an icon grid) was kept for a bigger device (`docs/settings.md`).
- Color themes, if the panel has colors.

**Still to do when it comes:**
- Choose the panel; see whether a larger memory LCD at a fair price exists, or what else keeps the
  battery life in weeks (the reason the handheld uses one). E-paper was ruled out for the handheld.
- Framebuffer and screen buffers grow with the pixels (4 bits a pixel: 800 × 600 is 240 KB):
  they go to PSRAM; the display's transfer time sets how fast whole-screen changes are.
- Look at every built-in app on the big panel and use the room where it helps (two sides for Mail,
  Memo Pad, Address, Files; more of a day in Date Book).
- Bigger fonts or scaling for a lower pixel density, if the panel needs them (art is drawn natively,
  never scaled: CLAUDE.md §2).
- Perhaps landscape as well as portrait.

## Flip phone (someday)

A cellular flip phone running Almanac (user, 2026-12-18): a small screen, a T9-style keypad, **no
writing area on the screen**, a microphone, a speaker, a buzzer and vibration, and cellular.

**Already there:**
- Cellular texts (`os/cell.c`, `os/sms_pdu.c`, the Messages app) on a SIMCom A7670 by AT commands
  (`docs/cellular.md`); the modem kept on while the device is off.
- Microphone, speaker, buzzer and vibration as parts and features (`os/pda_mic.c`, `os/aout.c`,
  `os/sounds.c`, `buzzer_pwm`, `vibrate_pin`).
- Features for apps: a device without touch says so (`PDA_FEAT_TOUCH`), and a card app that needs
  the pen lists `"touch"` in its manifest's `"uses"`, so the Store and the launcher say it will not
  work there.
- Keyboard focus (revision 28): Tab, arrows, Enter move through and work any form's controls.
- Word lists for suggestions (`os/words.c`: English built in, other languages' files on the card),
  which predictive T9 can use.
- Small screens: the screen size is read at run time.

**Still to do when it comes:**
- **Working with keys only.** Every built-in app, menu, dialog and list usable with the keypad, the
  arrows (or a D-pad) and soft keys; the Home, Menu and Find buttons moved to keys. The silkscreen
  becomes optional: with no writing area the app area is the whole screen. A screen test mode that
  uses keys only, to check each app.
- **T9 text entry:** multi-tap and predictive (from the word lists; Greek, Cyrillic and kana keypads
  too), a key to switch, numbers held down; in every field.
- **Voice calls** (done in the simulator 2026-12-19, `docs/phone.md` "Calls"): a dialer, incoming-call screen, call log, contacts' numbers from Address Book,
  in-call volume and the speakerphone; the modem's own voice path (the A7670's PCM or analog audio)
  joined to the phone's microphone and speaker; emergency numbers; audio routing through
  `aout_*`. A new `docs/` page and decisions first (certification, emergency calls: `docs/licensing.md`).
- **Small screens:** forms for about 240 × 240 still fit if the panel is that size; smaller ones
  (176 × 220, 128 × 160) need layouts checked with `--panel WxH` and maybe smaller fonts.
- **The flip:** opening and closing as a wake source and to answer or end a call (a hall sensor);
  maybe a small outer screen for the time and who is calling.
- **Power:** the modem's standby current sets the battery life; measure it (§3 rule 7).
- Which apps make sense with keys only, and how the launcher looks on a small screen.

**Decided by the user 2026-12-19** (`docs/phone.md`): a 2.8" 240 × 320 screen, no touch, number keys
with soft keys, a 4-way pad and three shortcut keys, and a small black-and-white lid screen. Its
layout, key layer and lid run in the simulator (`pda-sim --device phone`). **Decided 2026-12-20:** a camera
built in on the outside of the lid (the camera module's board inside: `docs/camera.md` "Built
in"), and at least two weeks of standby with cellular on, VoLTE required (`docs/phone.md`
"Battery life").

**Open questions for the user** (when the time comes): which chip and modem (4G Cat-1 like the
A7670, or another); which built-in apps it keeps; whether it takes expansion modules.

## Other ideas

Add more here as they come up (each with what is there already and what is left).
