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
| Lid screen | About 1.3"-1.5", black and white: the time, what came in, who is calling. Two options (2026-12-21): front-lit e-paper (hoped for) or a memory LCD ("The lid screen: e-paper or memory LCD") |
| Camera | Built in, on the outside of the lid (2026-12-20): the camera module's board inside, `docs/camera.md` "Built in". No front camera: closed, the lid camera faces the user |
| Standby | At least two weeks with cellular on, VoLTE required, ready for 5G-only areas later (2026-12-20; "Battery life" below) |
| Closed | Sleep or Doze, the small screen on or off, a side key showing it: Settings ▸ When Closed (2026-12-20) |
| Flashlight | A white flash LED beside the lens on a flash driver, also the photo flash (2026-12-20; "Flashlight" below) |

## The screen

From the top: the status line (16 rows), the app area (240 × 284) and the soft keys' names (20 rows).
Row 0 is still the app area's first row in all code: the framebuffer keeps the status line as its
*last* 16 rows and puts it at the top when it sends the picture (`row_at()` in `ui/fb.c`).

- **Status line** (`ui/phonebar.c`): signal, Wi-Fi, Do Not Disturb and the launcher's title-row
  icons at the left; how letters are typed, the battery and the time at the right.
- **Soft keys**: forms name them by themselves (`ui_form_soft_names()`): OK where a form has OK and
  Cancel, else Menu or the default button, at the left, Select in the middle, the form's Cancel, Done, Close, Back, Up, List or Games at the right. A dialog
  that is not a form sets them with `ui_soft_set()`, and the launcher with `ui_phonebar_set_names()`.
  A short message's action (Undo) takes the left one while it shows.

## The keys

`os/keypad.c` stands between the keys and the apps. It turns the raw keys into events apps know:

| Key | Does |
|---|---|
| Arrows | Move the ring to the nearest control that way; inside lists, tables and text, move there; on a page of text, scroll it first |
| OK | Return: works the control with the ring; in a one-line field, the form's OK or Send. Held: the row's or icon's menu (the pen held still); in text, ticks the box on the line, opens the `[[link]]`, or gives Select, Copy and Paste |
| Left soft key | OK in a form with OK and Cancel, else Menu, else the default button. Held: always the menu |
| Right soft key | The form's way out; an app without one closes |
| Back | In text, rubs out; with nothing left to rub out, the same as the right soft key |
| End | Hangs up. Without a call, the launcher. Held 1.2 s: turns the phone off |
| Call | Answers; during a call shows it again; else calls the contact, conversation or number chosen, or opens Calls |
| 0-9 in text | Words, one press a letter (below); or the letters on the key in turn (the next key, or 1 s, accepts one). Held: the digit |
| # in text | abc, Abc, ABC, 123 in turn (kana: あ, ア, 123). A sentence starts with a capital by itself. Held: words, kana or the letters of a Greek or Cyrillic language, Latin letters (setting `keys.kind`) |
| * in text | Symbols; typing kana, ゛ ゜ and small kana on the one before the cursor |
| Down after kana | Kanji (below) |
| * held | The pointer: arrows move it, OK is the pen. For anything the keys can't reach yet |
| Volume | `voice.volume`, also while the phone is closed; silences a ringing phone; the call's own volume during one (`call.volume`) |

In the apps: Left ticks a to-do and OK opens it; Left and Right are the day before and after in
Date Book and the date dialogs; letters start a new memo, event or to-do, or look up a name in
Address Book (`OS_APP_LETTERS`); Terminal has a Keys menu for Tab, Esc and Ctrl.

In the launcher the arrows move over the icons, letters find an app, and the soft keys are Menu
and Find. Apps with no use without a pen set `OS_APP_NEEDS_PEN` and are not offered (Sketch Pad, Macros).

### Words on the number keys

One press a letter; done 2026-12-19 (`ui/wordkeys.c`, `words_by_keys()` in `os/words.c`,
`tests/ui/flipwords.txt`). `os/keypad.c` sends the keys on as `KEY_WORDS...` and the field's form
handles them in the order they were pressed.

- The likeliest word stands in the field, underlined, until a space (0), punctuation (1), an arrow
  or OK ends it. `*`: the next word it can be. Down: all of them, and Spell... (letter by letter;
  the word is learnt). `#`: its capitals. Back: the last key taken away.
- The order: words the user picked before (`PDA/words/picked.txt`, one a line, the newest last, 100
  at most; only with "Learn new words" on), then our own list of common English words (in
  `os/words_builtin.c`), then the word lists' ranks.
- No word has just those letters: the beginning of the likeliest longer one. No word begins so
  either: the keys' first letters, to be put right with Spell....
- Where words make no sense (passwords, phone numbers, searches, addresses, Terminal) the keys tap
  through their letters. Greek and Cyrillic words come from their lists on the card, if there are.
- Every block of each list whose first letters fit the keys is read at each press. The time that
  takes on the device has not been measured.

### Kana on the number keys

Done 2026-12-20 (`os/keypad.c`'s `k_kana`, `tests/ui/flipkana.txt`), the way Japanese phones type:

- For a user whose languages include Japanese, # held offers kana beside words and Latin letters;
  with Japanese first, kana are what a field starts with. Each key is a row of the kana table, tapped
  through as letters are (1 あいうえお and the small vowels, 2 か ... 8 や ゆ よ ゃ ゅ ょ, 9 ら, 0 わ を
  ん ー 、 。 ？ ！), the digit last; a key held is its digit.
- `*` gives the kana before the cursor its other forms (`UI_KANA_MARK`, `ui_kana_mark()`: は ば ぱ,
  つ っ づ); with nothing to change it shows the symbols. `#` goes through あ, ア (katakana) and 123.
- **Down** converts the kana typed since the last choice, as Space does on a keyboard (`docs/kanji.md`,
  with `PDA/words/ja.kanji` on the card); while phrases are chosen Down and Up change one, Left and
  Right move between them, OK keeps them and Back has the kana back. Without the dictionary, Down is
  an arrow as before.
- The field's own romaji and conversion follow the alphabet (`ui_stroke_alphabet()`): the keys set
  hiragana or katakana while they type kana and Latin while they type anything else, so "ka" tapped
  in Latin letters stays ka.
- Kana suggestions after two kana or more work as with a keyboard: Right takes the one shown.

### Making a screen work with the keys

- Forms do by themselves. Something an app draws in a gadget and the pen can tap gives its places
  one by one in `ui_gadget_t.spot`; the arrows go from one to the next and OK taps it.
- Or the gadget moves one place itself (`ui_gadget_t.key`), as a day timeline does: Up and Down go to
  what begins next, an item or an empty half hour, Left and Right to the items beside it.
- Styled text (`UI_RICH`, also card apps' text views): Up and Down go through the links in the order
  they are read and turn the page when there are no more in sight; OK follows one, held it offers the
  text to copy. Left and Right stay the app's (Bible: the chapter before and after).
- What a card app draws itself (a board, cards, a map) it names with `pda_key_spots` (`pda.h` revision
  65, `ui/keyspots.c`): single places or grids. The arrows move a frame between them and the controls,
  and OK is the pen on the frame's middle, so an app that takes the pen needs nothing more. Past a side
  with more to scroll to, the arrow can be the app's; a map keeps all four, and Back leaves it.
  `tests/ui/flipspots.txt`.
- Return in a one-line field goes to the app when neither the field nor a default button uses it.
- A list with headings between its rows says which they are in `ui_list_t.skip`.
- A table says which column OK taps in `key_col`. A field for phone numbers sets `tel`: digits first.
- A hint that says "Tap ..." gets a row in `os/tr_keys.c` with the words for keys; `tr()` uses them on
  the phone, and they are translated like any other text.
- An app's keys begin at its main control each time it starts; `ui_form_keys_at()` says another.
- Help: `assets/help/en-keys.md` has the pages that are different with keys.
- `tests/ui/flipapps.txt` works the built-in apps this way.

## Calls

Done in the simulator 2026-12-19, untested on a real modem. The user's choices: an incoming call rings
and opens over any app; opening the phone answers and closing it hangs up; voicemail and the
speakerphone are in the first version.

- **`os/call.c`** is the call: its state (from the modem's `+CLCC` lines, asked for every 5 s as well),
  ringing, answering, tones, mute, speakerphone, volume, voicemail and the list. `os/cell.c` still owns
  the modem and sends its commands (`cell_at`). Offered only where `call_can()`: a device with the
  phone's keys and a cellular modem. The voice goes from the modem to the earpiece, speaker and
  microphone without passing through the processor, so **the schematic must wire the modem's audio to them**.
  On the Almanac itself (Rev 1 and later, 2026-12-31) the modem is on the cellular module, so its voice comes over the
  slot as PCM (`docs/expansion.md`, pins 25-28) and the processor passes it to the codec and from the board's
  microphone; no earpiece: speakerphone, a wired headset or Bluetooth (`docs/audio-out.md`).
- **`apps/calls`**: the list and dialling (`calls.c`; 0 held is +, 1 held calls voicemail) and the call's
  own screen (`call_screen.c`), which can be put away while the call goes on.
- An app says what the Call key means on its screen with `call_set_here()` (Address, Messages, Calls).
- The list is `PDA/calls/calls.jsonl`, one line a call: `{"num":"+447700900123","name":"Ana Ng",
  "time":1797673260,"kind":"out","secs":65}`; `kind` is `out`, `in`, `missed` or `declined`, `num` is
  empty when withheld, `secs` is left out when nobody answered. Over 64 KB, the older half goes.
- Ringing follows Settings ▸ Sounds, quiet hours and Do Not Disturb. Closing a ringing phone only
  silences it; opening it again answers. Music pauses for the call. Texts during one go to the
  notification list without a dialog. At the ear the screen goes dark as usual; OK lights it.
- **Voicemail** is the network's: it sends how many messages wait, and they are heard by calling it.
  The number comes from the SIM, or from Calls ▸ Voicemail Number....
- **Emergency numbers** (112, 911, 000, 08, 110, 999, 118, 119) are dialled without a SIM or its PIN,
  turn Cellular on and airplane mode off, and work from the lock screen with the Call key. What a phone
  sold to the public must do here is set by law and certification and has not been worked out
  (`docs/licensing.md`).

Limits: one call at a time (a second caller is shown and logged as missed, or rings here when the first
call ends); no holding or conference; codes such as `*100#` are refused. A private contact's calls show
the number only. Waking from fully off to show a caller takes as long as the OS takes to start, which has
not been measured on the device.

## The lid

Closing the phone (`KEY_LID` down) turns the main screen off, but the OS keeps running (`doze()` in
`os/os.c`, as while recording a track), so texts and mail arrive. `os/lid.c` draws the small screen each
minute and when something on it changes. Opening wakes the phone; the side keys don't.

**Settings ▸ When Closed** (`apps/settings/set_pages.c`, `closed_app`; user, 2026-12-20; only with a lid):

- **When closed: Sleep** (`lid.sleep`, the default) or **Doze**. Sleep: between events the processor
  sleeps in place, its memory and pins kept (`hal_power_nap()`), woken by the modem, the lid, a side key,
  USB, the charger, and the RTC for the small screen's minute or an alarm; the minute's wake doubles as
  the check for mail and alerts (the wait is never over 60 s). It goes back to sleep after each one.
  Music, a GPS track or a call keep it dozing awake (`closed_sleeps()`). Doze: awake throughout.
  Nothing restarts, so a call rings at once. The firmware's `hal_power_nap()` says "not yet" until
  Phase 2 is written with the board (`port/common/hal_common.c`); until then Sleep waits awake and Battery
  Use counts it so.
- **Small screen on** (`lid.screen`): off, it is blank, but a ringing call still shows its caller.
- **A side key shows it** (`lid.keywake`): with the small screen off, a side key pressed and let go
  shows it for 10 s (`lid_show()`, `LID_SHOW_MS`) instead of changing the volume; the processor wakes
  for it, draws, and sleeps again. With the screen on, the side keys are the volume as before.
- **Flashlight**: its brightness (below).

A side key acts when it is let go while the phone is closed, so that holding one for a second
(`SIDE_HOLD_MS`) can turn the flashlight on or off instead (`tests/ui/flipclosed.txt`). During a call
the side keys are its volume at once, as before.

### The lid screen: e-paper or memory LCD

Asked 2026-12-21. The user likes e-paper for the lid screen because it keeps a **flat-battery picture** with
no power, and reads well **in sunlight**. Both kinds hold a still picture for almost nothing. The difference
is the cost of a change:

- **Power:** a memory LCD (Sharp LS013B7DH05, 1.26") holds a picture for a few µA and changes instantly. A
  small e-paper (Good Display GDEY0154D67, 1.54", 200 × 200, SSD1681 controller) uses nothing to hold one and
  a few mA for about 0.3 s per partial change. With the minute's clock that averages about 20-30 µA against a few µA:
  under 1 % of the standby budget either way (figures from makers' pages, to check against the datasheets).
  Without a minute clock (date, missed calls, the battery), e-paper is the cheaper one.
- **Price (2026-12-21, sellers' pages):** e-paper is cheaper. GDEY0154D67 about $6 each in ones from Good
  Display, $2.60 at very large volume; the Sharp about $9.50 at 1,120 from Digi-Key (not stocked, 28 weeks),
  about $7 at 10 from LCSC. E-paper needs a few cents of parts more (the controller's boost: an inductor, a
  MOSFET, diodes and capacitors); the 1.26" Sharp runs from 3 V with no boost.
- **Against e-paper:** ghosting from partial changes (a full refresh, with its flash, every so often: once an
  hour, or when the phone opens), slow below about 0 °C (the controller reads its own temperature), and no
  light of its own (a front-lit version exists, about $10-13). Fine for a caller's name: 0.3 s.

**Decided (user, 2026-12-21): two options, both tested, and maybe both sold** (perhaps as kits rather than
finished phones): **front-lit e-paper**, the one the user hopes to use, and **a memory LCD** (Sharp
LS013B7DH05 or alike). Plain e-paper without a light is not an option. One firmware runs either: the lid
panel is a part chosen in the device's parts list and in Settings ▸ Parts (for a kit built either way). The
memory LCD speaks the same commands as the main PDA's Sharp panel (`third_party/sharp-memory-lcd-driver`), so
it needs little new code; it goes blank with no power, so only the e-paper keeps the flat-battery picture.
The e-paper's front light is a part of its own (`lid_light_pwm`, a PWM pin and a gated LED supply, off unless
lit): it comes on with a ringing call, a side key showing the screen, or an alarm, for as long as the screen
is shown (Settings ▸ When Closed ▸ **Lid light**: Off / In the dark, by the light sensor or the hour /
Always; only with the e-paper), and Battery Use counts it. Firmware work for the e-paper: an
e-paper part driver (SSD1681 over SPI, partial and full refresh, the BUSY pin waited on by interrupt),
`os/lid.c` grouping its changes and doing the full refresh, and `os/lowbatt.c` drawing a flat-battery picture
(and "Charge me", in the user's language) on the lid screen just before the phone turns itself off, so it
stays there with no power. The simulator gets an e-paper look for the lid (`--lid epaper`: the refresh's
flash and its time).

**Built in the simulator 2026-12-21:** `hal_lid_kind()`, `hal_lid_refresh()` (a full refresh),
`hal_lid_light_present()` / `hal_lid_light()` (defaults in `port/common/hal_common.c`: a memory LCD, no light);
`os/lid.c` puts every picture up through `put()`: on e-paper a full refresh every `LID_REFRESH_EVERY` (60)
updates and after each closing; the light (`lid.light`: Off, At night 19:00-07:00 by the clock, the default,
Always) comes on with a ringing call or a showing, and the first side-key press lights it in the dark instead of
changing the volume; Battery Use counts it ("Lid light", `BATTUSE_MA_LIDLIGHT`); `lid_flat_battery()` draws the
flat battery and "Charge me" when the battery runs out. The simulator's `lid kind memory|epaper|epaperlit` draws
e-paper as it looks (paper, ink, ghosts until a full refresh, warmer when lit); `lid refreshed N`, `lid light is
PCT|off`; `tests/ui/fliplid.txt`.

## Flashlight

The user's choices (2026-12-20): a white flash LED beside the lens on the outside of the lid (neither
camera board has one), on a small **flash driver** (SG Micro SGM3140, Awinic AW3641 class, about
$0.20-0.40) driven by the main chip, so the light needs no camera board powered; turned on by the
launcher's quick button (a PDA's title row) or the launcher's Options menu (a phone has no quick
buttons), a side key held a second while closed, the **Flashlight** app, and **Flash: On** in Camera.

- `hal_torch_*` (`hal.h`): the part `torch_pwm` (`drivers/torch_pwm.c`: `PIN_TORCH_PWM` dims the
  steady light, duty = level²; `PIN_TORCH_FLASH` fires the photo flash, which the driver ends itself),
  else `hal/absent/torch.c`. Check the chosen part's datasheet: some drivers count pulses for levels.
- `os/torch.c`: on and off, three brightnesses (`torch.level`: 20, 50, 100 %), the flash for Camera
  (on before the capture, off when its data starts). While it is on the device dozes instead of turning
  off (the pin stays driven), and an empty battery turns it off. Battery Use counts it as
  **Flashlight** (`BATTUSE_MA_TORCH`, 150 mA at full).
- `apps/flashlight`: a lamp to tap, Turn On / Off, the brightness; offered only where there is a
  flashlight (`OS_APP_NEEDS_TORCH`). `tests/ui/{fliptorch,torch}.txt`.
- The simulator's phone has one (`part builtin torch` on a PDA); the closed lid shows the lens and the
  LED, lit while it is on. Scripts: `torch is off|on|flash|PCT`, `torch flashed [none]`.

## Battery life

The goal (user, 2026-12-20): **at least two weeks** in standby with the modem on, so calls and texts
arrive at once; the battery's size follows the whole phone's. **VoLTE is required**, and the design
must suit a 5G-only future (`docs/decisions.md` 2026-12-20).

- **The budget** (worked through part by part in `docs/phone-parts.md`, 2026-12-21): the modem idle on LTE, listening every 1.28-2.56 s, about 1-2 mA; the main chip
  asleep 0.3 mA; the lid screen about 0.1 mA: 2-2.5 mA in all, so two weeks needs about 850 mAh.
  PSM and long eDRX are not used (they delay calls by minutes). Estimates until a board is measured.
- **Battery Use** (Settings ▸ Power) counts the modem as **Cellular**: on the network while open or
  closed (`BATTUSE_MA_CELL`, 1.5 mA), and a call at `BATTUSE_MA_CALL` (250 mA). A cellular module on
  the PDA is counted the same way instead of as a module (`tests/ui/flipbattuse.txt`).
- **VoLTE:** the modem reports its IMS registration (`AT+CIREG`, 3GPP TS 27.007; `cell_volte()`), and
  Calls says "No VoLTE here: calls may not work." when it has none (`tests/ui/flipvolte.txt`). The
  commands are from the standard, untested on a modem; the A7670 manual must confirm them.
- **Already quiet:** the signal is asked for only while Messages or Calls shows (`cell_watch`), calls
  are polled (`AT+CLCC`, 5 s) only during one, and nothing uses cellular data (the OS has none).
- **A closed phone sleeps** (user, 2026-12-20; "The lid" above): the processor sleeps in place
  between events instead of dozing awake at about 20 mA, counted as **Asleep, closed** at
  `BATTUSE_MA_NAP` (0.5 mA: chip, PSRAM, small screen). In `tests/ui/flipbattuse.txt` eight closed hours
  went from 82 % of the day's use ("Small screen") to 10 %; the modem is now the biggest part. Doze
  stays as a choice. On the board this needs Phase 2's `hal_power_nap()`: the RP2350's sleep with the
  system clock stopped, woken by the GPIO lines and the AON timer, SRAM and PSRAM kept (in
  self-refresh), measured with the Power Profiler.
- **Modem sleep** (`AT+CSCLK=1`) needs the modem's DTR wired to the main chip, to wake its UART
  before a command: a pin to choose with the schematic.
- **Still to do:** `hal_power_nap()` on the RP2350 (Phase 2); the modem's RI on a wake line; the fast
  path from RI to ringing after a wake (under 1 s); measuring idle at good and poor signal, a call, a text and an hour of lid screen
  with the Power Profiler (`docs/power-log.md`); choosing the modem by measured idle current (SIMCom
  A7670, Quectel EG915U / EC200U, Fibocom) and checking a RedCap module's for later.

## In the simulator

`pda-sim --device phone` draws the whole phone; its keys can be clicked. On the PC's keyboard: the
arrows, Return (OK), Backspace (Back), F1 and F2 (soft keys), F3 (Call), F4 (End), F6-F8
(shortcuts), Page Up/Down or `]`/`[` (volume), 0-9, `S` or `*`, `D` or `#`, and `L` to close and open it.

Scripts: `key soft1 soft2 ok call end back volup voldown 0`..`9 star hash`, `lid close|open`,
`checklid NAME` (like `check`, for the lid screen) and `bodyshot FILE` (the whole phone). A screen
test for the phone has `# device: phone` in its first three lines (`tests/ui/flip.txt`).

## Porting

A device says it has these keys with `PDA_KEYPAD_PHONE` in its `pins.h`. Nothing drives a real
keypad's extra keys or a lid screen yet (`hal_lid_*` in `port/common/hal_common.c` say there is none).

## Left to do

- ~~The card apps that draw their own boards, grids and maps~~: done 2026-12-20 with `pda.h` revision 65's key
  spots (`pda_key_spots`); every card app works with the keys (`../Almanac-Apps`, `tests/flip*.txt`).
- ~~The lid screen's two options in the simulator~~: done 2026-12-21 (below). Left: the e-paper driver itself
  (SSD1681), the light's part `lid_light_pwm`, and choosing the kind in Settings ▸ Parts for a kit, once the
  phone has a board.
- Calls on a real modem: every command, the audio wiring, echo in speakerphone, and what certification asks.
- The parts: chip, modem, main and lid screens (the lid: front-lit e-paper or a memory LCD, both to be tested, above),
  lid switch. **Estimated on paper 2026-12-21 (`docs/phone-parts.md`):** 1.5-2.9 mA in standby, so two weeks of
  standby needs 500-960 mAh and two weeks of light use about 1,500 mAh; a Cat-1bis modem with VoLTE now, RedCap
  later. Next: the user's carrier, two modem evaluation boards, VoLTE and sleep measured. Nothing measured yet.
