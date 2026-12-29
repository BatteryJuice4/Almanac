# Alert sounds: apps' own, the user's choice for each app, contacts' ringtones

Built 2026-12-28 at the user's request: apps may have their own notification sounds; the user
may choose another sound for any app's notifications in the system settings, and put it back to
**the app's own** (not only the system's); each contact may have a ringtone and a text-message
sound. It is meant for the flip phone too (`docs/phone.md`). The user chose (2026-12-28):

- a sound is a **tune or a recording**: tunes (the notation of `pda_tune_play`) play on a buzzer
  or the speaker; recordings (WAV files) play on the speaker or headphones, a tune standing in
  where they can't;
- contacts keep theirs in `contacts.vcf` as **`X-ALMANAC-RINGTONE`** and
  **`X-ALMANAC-TEXTTONE`** (vCard has no such property; other programs keep `X-` lines);
- apps list theirs in `manifest.json` and post with **`pda_notify_sound`** (`pda.h` revision 71).

Code: `firmware/os/alertsnd.c` (names, choices, lists), `os/alertsnd_pick.c` (the chooser),
`os/alertwav.c` (recordings), `os/tune.c` (the notation, shared with games), `os/sounds.c`
(playing). Tests: `tests/unit/test_alertsnd.c`, `tests/ui/alertsounds.txt`.

## Names ("specs")

A sound is named by a short text, kept in files and settings and never shown:

| Spec | Means |
|---|---|
| `""` | the default for where it is set: the next choice down the order below |
| `system` | the system's sound for the kind (Settings ▸ Sounds ▸ Tones...) |
| `none` | nothing: no sound and no vibration (since 2026-12-29; it vibrated before) |
| `vibrate` | vibration only (the standard pattern's), also with Settings ▸ Sounds at Sound; offered as **Vibrate only** in every list of sounds on a device with a motor (2026-12-29) |
| `standard` | the two sounds alerts had before names (2026-12-12): the message pair, the ring |
| `chime` `ping` `chirp` `drop` `knock` `trill` | built-in message sounds (our own tunes) |
| `marimba` `oldbell` `rise` `bounce` `pulse` `waltz` | built-in ringtones (our own tunes) |
| `app:NAME` | a sound the app lists in its manifest |
| `file:NAME` | `NAME.wav` in `/sd/PDA/sounds/`: the user's own recording |

The built-in tunes are written for a piezo's loudest range (octaves 6 and 7, about 1-4 kHz) and
are original. A spec that is not there any more (an app removed, a file deleted, a name mistyped
in a file) plays the system's sound; nothing fails.

## What plays

- **A notification of an app**: the sound the user chose for the app, else the one the app asked
  for (`pda_notify_sound`'s name), else the app's own default (its manifest's `notify_sound`, or
  for a built-in app the table in `alertsnd.c`: Mail `chime`, Mesh `chirp`), else the system's
  message sound. An app that asks for `none` stays quiet whatever the user chose: it means the
  news is not worth a sound. Since revision 71 `pda_sound(PDA_SOUND_MESSAGE)` from an app plays
  its notification sound too, so the user's choice reaches older apps.
- **A text message**: the contact's text tone, else as a notification of Messages.
- **A call**: the contact's ringtone, else the system's ringtone. A ringtone repeats for about
  100 seconds, longer than any network rings; a tune that ends on a note gets a short pause
  added before it starts again.
- **An alarm** (added 2026-12-29, user: "Add a ringtone choice to Date Book alarms too"): a Date
  Book event's own sound, else Date Book's alarm sound, else the system's alarm sound; a Clock
  alarm (a list of up to 999 since 2026-12-29), its own sound, else the Clock's sound, else the
  system's (several at one minute: the first in the list); a Clock timer (2026-12-29, user:
  "Let timers have their own alarm sound too"), its own sound, else the timers' sound, else the
  system's (the focus timer: the timers' sound; several ending at once: the first in the list);
  card apps' reminders, the system's. The standard alarm is the beeps alarms always had; any sound repeats for about
  85 seconds (`SND_ALARM_MS`) or until a tap, a recording too. Alarms are heard in quiet hours,
  at volume 90 on the speaker, as before. A snooze, and the alarm that wakes the device from
  off, ring with the alarm's sound: each armed slot's sound and its Wake to radio are written to
  settings as the device turns off (`alarm.soundN`, `alarm.radioN`; the record kept through
  turning off is full).
- The tick of a tap and `pda_beep` are not named sounds; they are as before.

Everything still follows Settings ▸ Sounds: sound, vibration, both or neither; quiet hours; Do Not
Disturb. A recording plays only with the speaker chosen for alerts (`docs/audio-out.md`); on a
buzzer its tune stands in, else the standard sound for its kind. When an app's sound is playing
on the speaker, a message's sound is skipped and a ring stops it, as before.

Recordings play on the output in use: the speaker, or headphones when they are plugged in.

## Where the choices are kept

| What | Where |
|---|---|
| The system's message sound and ringtone | settings `sound.message`, `sound.ring` (`""` = `standard`) |
| The user's sound for each app | `/flash/appsounds.json`: `{"mail": "drop", "com.example.app": "file:Bell"}`; an app not there plays its own; up to 64 apps; in the nightly backup as `app-sounds.json`; Settings' reset of Notifications empties it |
| A contact's ringtone and text tone | `contacts.vcf`: `X-ALMANAC-RINGTONE:oldbell`, `X-ALMANAC-TEXTTONE:file:My song` (TEXT escaping); no line = the system's |
| A Date Book event's alarm sound | `datebook.ics`: `X-ALMANAC-SOUND:rise` inside the event's `VALARM` (TEXT escaping; other calendar programs keep the line and play their own sound); no line = Date Book's |
| A Clock alarm's sound | `/flash/alarms.json`: `"sound":"rise"` in the alarm (`""` = the Clock's) |
| Date Book's and the Clock's alarm sounds | settings `datebook.alarm_sound`, `clock.alarm_sound` (`""` = the system's) |
| A timer's sound | `/flash/timers.json`: `"sound":"pulse"` in the timer (none = the timers') |
| The timers' sound | setting `clock.timer_sound` (`""` = the system's alarm sound) |
| The system's alarm sound | setting `sound.alarm` (`""` = `standard`) |
| Each app's choice in Do Not Disturb | `/flash/dnd.json`: `{"weather": "sound", "clock": "silent"}` (`silent`, `vibrate`, `sound`); an app not there is silent, the Clock vibrates; up to 128 apps; in the nightly backup as `dnd.json`; Settings' reset of Sounds empties it |
| The user's recordings | `/sd/PDA/sounds/*.wav` (16-bit PCM or IMA ADPCM, mono or stereo, up to 48 kHz) |

## Do Not Disturb, muted (2026-12-29, user)

- **Do Not Disturb** is the switch (the launcher's bell, Settings ▸ Sounds) or its schedule
  (Settings ▸ Sounds ▸ Do Not Disturb on a schedule: settings `sound.quiet`, `sound.quiet_from`,
  `sound.quiet_to`, which were quiet hours). While it is on, each app's alerts (notifications,
  pda.sound, beeps, reminders, alarms, timers; calls as the Calls app) do what the user chose for
  the app in **Apps...** (`alertsnd_dnd()`): silent, vibrate only or sound. At first every app is
  silent and the Clock vibrates; the system's own alerts (low battery) are silent. Key ticks
  stop. Whose an alarm is: the Clock's and timers' `clock`, Date Book's `datebook`, a card app's
  reminder its app (`os/alarm.c`).
- **Quiet hours** let alarms be heard; at the first start with this version (`snd_init()`,
  setting `dnd.moved`) a user who had them gets the Clock and Date Book set to Sound, so their
  alarms still ring in the schedule.
- **Volumes** (`os/volume.h`, user 2026-12-29): media (`voice.volume`), notifications
  (`sound.vol_notify`, 70), ring (`sound.vol_ring`, 80), alarms (`sound.vol_alarm`, 90) and
  calls (`call.volume`, 0..5). A message, a reminder or a key tick plays at the notification
  volume, a call's ring at the ring volume, an alarm or a timer at the alarm volume, an app's
  beep at the media volume; a Wake to radio alarm plays the radio at the alarm volume.
- **Muted** is one of them at 0: its alerts vibrate only (a beep is nothing); with the alarm
  volume at 0 a Wake to radio alarm vibrates instead of playing the radio (also in Do Not
  Disturb with the Clock not at Sound).
- **The side buttons** change the volume that matters now (`vol_active`): a call's during a
  call, the ring while one comes in (they no longer silence it), the alarm's while one rings
  (they no longer stop it), media while something plays (music, the radio, an app's sound),
  else notifications. The volume bar (`ui/volbar.h`) shows it at the right, beside the
  buttons: drag it, tap its icon for every volume; it goes 2 s after the last press or touch
  (5 s opened from Settings ▸ Sounds ▸ Volumes...). While it shows, a phone's Left and Right
  choose the volume (every one showing), Up and Down set it, Back closes it, and the side keys
  change the one marked.
- **Each output keeps its own media volume** (user, 2026-12-29): the speaker, the jack, the
  audio module and each Bluetooth device by its address (`vol.out.*`; `vol.out` names whose
  `voice.volume` is). When the output changes, the one left keeps its level and the one now in
  use gets its own back; the first time, headphones and Bluetooth start at 40 at most. A
  forgotten Bluetooth device's level goes with it. Alert volumes stay one for all.
- **The schedule** shows the crossed-out bell while it has Do Not Disturb on (the launcher's
  bell too); turning it off then keeps it off until the schedule ends (`sound.quiet_skip`).
- "Vibrate only" (from a spec, Do Not Disturb or muted) vibrates even with Settings ▸ Sounds at
  Sound; Off stays off. A device without a motor: nothing.
- A sound being chosen (Settings, the lists of sounds) plays in the schedule's hours but not
  with the switch on, as before; muted, it vibrates.

## Where the user chooses

- **Settings ▸ Sounds ▸ Tones...** (it replaced Try Message: each sound is heard as it is marked):
  the system's message sound and alarm sound, and the ringtone where calls can come (a cellular
  part).
- **Date Book ▸ Event Details ▸ Sound...** (beside the alarm, greyed with no alarm): the event's
  own; **Default** is Date Book's. **Date Book ▸ Options ▸ Alarm Sound...**: Date Book's.
- **Clock ▸ an alarm ▸ Sound:**: the alarm's own; **Default** is the Clock's sound. **Clock ▸
  Options ▸ Alarm Sound...**: the Clock's.
- **Clock ▸ Timers ▸ New / Edit ▸ Sound:**: the timer's own; **Default** is the timers' sound.
  **Clock ▸ Options ▸ Timer Sound...** (every Clock view's menu): the timers' sound.
- **Settings ▸ Notifications ▸ Sounds...**: the apps by name, each with the sound it plays;
  choosing one opens its sounds: **App's own (…)** first (puts it back), **System sound**,
  **None**, the app's own sounds, the built-in ones, the user's recordings.
- **Address ▸ Edit**: **Ringtone** and **Text tone**, the last two rows: **Default** (the
  system's), **None**, the built-in sounds (ringtones first for a ringtone), the recordings.

Every list is `ui_choose_marked`: arrows and OK work as taps do, and each sound plays when its
row is marked. Built-in sounds are listed Standard first, then those made for the kind (the
ringtones first for a ringtone or an alarm).

## For apps (pda.h revision 71)

```json
"sounds": {
    "ping": "T240 O7 E16 B8",
    "bell": {"file": "sounds/bell.wav", "tune": "O6 C8 G4", "title": "Bell"}
},
"notify_sound": "ping"
```

A string is a tune, or a file in the package when it ends in `.wav`; an object gives a file, the
tune that stands in for it, and a name to show (the key otherwise). Names: up to 32 bytes, no
`/ \ : "`. A name of the app's own wins over a built-in one of the same name. At most 64 notes
of a tune play. `pda_notify_sound(title, text, sound)` posts a notification and plays `sound` (a
name, `""`/NULL for the default, `none`); Lua: `pda.notify(title, text, sound)`; Rust:
`pda::notify_sound`.

## Memory

`hal_alert_area()`, 40 KB of PSRAM (`hal.h`): the recording player (up to 24 KB: a block of up to
4 KB as read and its 8,185 samples), 8 KB of scratch for reading the overrides file and
manifests (never the app heap, which Address Book and Date Book fill with records), and 8 KB for
the chooser's list (72 rows). SRAM: the tone row grew from 8 to 64 tones (`HAL_TONES_MAX`), about
1.2 KB more in the tone player and `sounds.c`.

## Untested on hardware

All of it runs in the simulator only. To check on the board: a recording on the TLV320DAC3101's
speaker (level, the 48 kHz interpolation of an 8 kHz file), the buzzer's tunes at octaves 6-7,
and the time from a call arriving to its ringtone (the contacts file is read once for the tone,
before ringing, and again for the name).
