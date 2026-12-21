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
| Lid screen | About 1.3", black and white: the time, what came in, who is calling |
| Camera | Built in, on the outside of the lid (2026-12-20): the camera module's board inside, `docs/camera.md` "Built in" |
| Standby | At least two weeks with cellular on, VoLTE required, ready for 5G-only areas later (2026-12-20; "Battery life" below) |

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

Closing the phone (`KEY_LID` down) turns the main screen off, but the OS keeps running (it dozes, as
it does while recording a track), so texts and mail arrive. `os/lid.c` draws the small screen each
minute and when something on it changes. Opening wakes the phone; the side keys don't.

## Battery life

The goal (user, 2026-12-20): **at least two weeks** in standby with the modem on, so calls and texts
arrive at once; the battery's size follows the whole phone's. **VoLTE is required**, and the design
must suit a 5G-only future (`docs/decisions.md` 2026-12-20).

- **The budget:** the modem idle on LTE, listening every 1.28-2.56 s, about 1-2 mA; the main chip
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
- **The big one, not done: a closed phone dozes.** Today closing the lid keeps the main chip awake
  (`doze()` in `os/os.c`) to run the lid's clock and hear the modem, about 20 mA by Battery Use's
  estimate: days, not weeks ("Small screen" in `tests/ui/flipbattuse.txt`). Two weeks needs the
  main chip **asleep** while closed and nothing plays or records, woken by the modem's RI (a call or
  a text), the lid opening, and an RTC alarm once a minute for the lid's clock (or a lid without
  the minute). That is a change to the power architecture: **the user decides** (asked 2026-12-20).
- **Modem sleep** (`AT+CSCLK=1`) needs the modem's DTR wired to the main chip, to wake its UART
  before a command: a pin to choose with the schematic.
- **Still to do:** a setting to switch the lid screen off; the fast path from RI to ringing after a
  wake (under 1 s); measuring idle at good and poor signal, a call, a text and an hour of lid screen
  with the Power Profiler (`docs/power-log.md`); choosing the modem by measured idle current (SIMCom
  A7670, Quectel EG915U / EC200U, Fibocom) and checking a RedCap module's for later.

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

- The card apps that draw their own boards, grids and maps (Chess, Board Games, Mines, Cards, Tens,
  Number Puzzles, Crossword, Mancala, Sheets, Maps, Graph, Pixels, Melody...): the arrows don't reach
  what they draw, so they need the pointer. `pda.h` has no way yet for an app to name those places.
  All 42 start and fit the phone's screen; the ones made of controls work (2026-12-20).
- Calls on a real modem: every command, the audio wiring, echo in speakerphone, and what certification asks.
- The parts: chip, modem, main and lid screens, lid switch. Standby current with the modem on and
  the lid screen showing sets the battery life, and has not been measured or estimated.
