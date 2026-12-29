# Music, podcasts and audiobooks

Plan item 23, step 4 (user, 2026-12-17; `docs/decisions.md` 2026-12-17). Built in the
simulator 2026-12-17; untested on hardware.

## What is where

- **The player is part of the OS** (`os/media.c`): a list of up to 1000 files, played in the
  background, so the music goes on when the app that started it closes and while the device is
  "off" (it dozes, as for a GPS track: `os.c`'s `keeps_going()`). One at a time.
- **Decoders** (`os/media_dec.c`): MP3 by minimp3 (CC0, `third_party/minimp3`), Opus in Ogg by
  libopus 1.5.2 (BSD-3, `third_party/opus`, fixed point, `firmware/media.cmake`) with our own Ogg
  page reader, WAV (16-bit PCM, mono or stereo, and IMA ADPCM) by `os/wav.c`. Tags from ID3v1,
  ID3v2.2–2.4 and OpusTags. Seeking: MP3 by its Xing table (else by bytes), Opus by bisection on
  the pages' granule positions (80 ms of pre-roll), WAV directly. The decoders were run over cut and
  damaged files under ASan and UBSan; `tests/unit/test_media.c` checks tones, lengths, tags and
  seeking with vectors made by `tools/mkmediavec.sh` (ffmpeg).
- **Output** goes through `os/aout.c` (speaker, headphones, Bluetooth; never an audio module,
  whose link is too slow) at 48 kHz, resampled linearly. Its volume is Settings ▸ Sounds'
  (`voice.volume`). Voice Memo and `pda_play` pause it (`media_other_sound`); headphone and
  Bluetooth buttons (play, pause, next, previous) go to it first.
- **Memory:** 208 KB of PSRAM (`hal_media_area()`): the decoder's state, a file buffer, the
  output ring, a 64 KB pool for the list's names and 16 KB for the speed. The 8 MB build still fits.
- **Places:** podcasts remember where they stopped in `PDA/podcasts/.positions.txt` (one line
  each: milliseconds, a tab, the name; -2 = finished), saved on pause, stop, track change and
  every 30 s. Audiobooks the same, in `PDA/audiobooks/.positions.txt`.
- **Audiobooks** (revision 74, 2026-12-29): `PDA/audiobooks/`, a folder a book, its files the
  chapters in name order (`A Book/01 Chapter One.mp3`); MP3, Opus and WAV. M4B/AAC only after a
  licence check (AAC's patents: `docs/licensing.md`).
- **Speed** (revision 74): 50 % to 200 % with the pitch kept, by WSOLA (`os/stretch.c`: frames of
  21 ms, each moved up to 5 ms to where it best continues the last, Hann windows half over half),
  before the resampling to 48 kHz. Voices stay clear; music wobbles a little. It belongs to the queue
  playing (a new queue starts at 100 %). `test_media` checks the length, the pitch and that there are
  no clicks at the joins. Its cost on the RP2350 is not measured: about 0.1 M multiply-adds per
  output frame searched, so roughly a tenth of a core at 16 kHz (estimate).
- **Now Playing** (`apps/nowplaying`, hidden): opened by the note in the launcher's title row while
  music plays or waits paused; Back / Play-Pause / Next / Stop, a place slider, the volume, and
  "Open" for the app that started it.

## For card apps (pda.h revision 53; audiobooks and the speed: revision 74)

`pda_media_*` (Lua `pda.media_*`, the `media` callback), `PDA_DOC_MUSIC` / `PDA_DOC_PODCAST` in
`pda_doc_list` (folders, sorted; `PDA_DOC_AUDIOBOOK` too), `pda_media_speed`, `pda_http_download` (a big file to the card through a `.part`
file, resuming with `Range:`) and `pda_doc_remove` (podcast episodes). Example
`sdk/examples/jukebox.pda`, test `tests/ui/music.txt`. The **Music** card app
(`../Almanac-Apps`, Rust) is the library, the podcasts (feeds read with the `webtext` crate) and the
audiobooks (a tab: books, chapters, where each was left, the speed).

## Not yet

- Checking on the board that the RP2350 keeps up: MP3 at 44.1 kHz stereo should take about a
  fifth of one core at 150 MHz, Opus in fixed point about a third (estimates; `bench` on the
  board will say). If it does not, decoding moves to core 1.
- Gapless playback, playlists saved by the OS, and a music library index (the card app lists files).
