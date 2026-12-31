# Voices for the languages SVOX Pico lacks (research, 2026-12-31)

Second plan of 2026-12-30, item 5. SVOX Pico (`os/speech.c`, Apache-2.0) speaks English, German, Spanish, French
and Italian. This page looks for **Japanese, Portuguese, Polish, Ukrainian and Greek**. Nothing here is built yet.

## What a voice must meet
- **Licence:** the engine is linked into the firmware, so its code must be permissive (MIT, BSD, Apache) or at most
  LGPL. GPL code is out (CLAUDE.md §9: it conflicts with BTstack's and cyw43-driver's terms), which rules out
  eSpeak NG and anything built on it (Piper's phonemizer too). Voices and dictionaries are files on the card; their
  licence must allow a sold device to use them: **no "non-commercial" (NC) and no "personal use only"**.
- **Size:** about 2 MB of working memory, borrowed from the app heap as SVOX's is (16 MB board), the processor's
  speed (RP2350 now, the final chip later), voice data on the microSD card. Neural voices (Piper, Kokoro, ...) need
  far more processing than this and are not considered.

## Findings, language by language

| Language | Best candidate | Engine licence | Voice / data licence | Verdict |
|---|---|---|---|---|
| **Japanese** | **Open JTalk** (text to sounds, with the MeCab-based dictionary) + **hts_engine API** (synthesis) + the **NIT ATR503 M001** voice | both Modified BSD | voice: CC BY 3.0 (its readme; 0.8 MB); dictionary naist-jdic: BSD-style (Debian's description; check its COPYING file) | **Usable.** Needs attribution in the notices. The dictionary is the big part: 23.6 MB packed, about 100 MB unpacked, on the card: lookups read it from the card, so speed must be measured on the board |
| **Polish** | **RHVoice** with the **Natan** voice | RHVoice's library: LGPL-2.1+, but **with MAGE (GPL-3) the whole is GPL-3**: it must be built without MAGE, which RHVoice says is possible | Natan: **CC0** in its own repository (Arch's package says CC BY-NC-ND; the voice's own LICENSE file is what counts). Magda: CC BY-NC-ND (not usable). The Polish language data has only GPL notices (RHVoice issue #885) | **Possible, two checks first:** that RHVoice works without MAGE, and the language data's licence (data files, not linked code, but unclear) |
| **Portuguese (Brazil)** | RHVoice with **Letícia-F123** | as Polish | voice: **CC BY-SA 4.0** (RHVoice's licence page); the language data's licence unclear | **Possible**, with the same checks. Share-alike applies to the voice file, not to the firmware |
| **Portuguese (Portugal)** | none found | | | **Nothing usable yet** |
| **Ukrainian** | RHVoice's Anatol, Natalia, Marianna, Volodymyr | as Polish | Anatol, Natalia: no full licence text (fall back to GPL notices); Marianna, Volodymyr: CC BY-NC-ND per Arch; the language data: **no licence** (issue #885) | **Not usable now.** Ask RHVoice's maintainers; issue #885 (2024) is about exactly this and still open |
| **Greek** | none found | | DEMOSTHeNES and the MBROLA Greek voices: free for non-profit use only; the Greek Flite port (2004) unfinished, no licence | **Nothing usable.** The way open is to make our own (below) |

### Making our own voices (Greek, and later Ukrainian or European Portuguese)
hts_engine API (BSD) synthesizes any HTS voice, so one engine could serve several voices of our own:
- **Recordings:** CSS10 has single-speaker Greek (about 4 h, LibriVox reader "Rapunzelina") and Japanese
  (15 h); the repository's licence is Apache-2.0 and the recordings come from public-domain LibriVox books.
  No Ukrainian, Polish or Portuguese in CSS10.
- **Text to sounds:** Greek spelling is regular enough for our own rules (stress is written), as Ukrainian's is.
- **Training:** the HTS training scripts on a desktop computer: days of processor time and much more memory than
  this laptop's 3.7 GB. A real project, not a quick add.

## Suggested order
1. **Japanese with Open JTalk + hts_engine:** all permissive, the voice small, only the dictionary's speed from the
   card to measure. Check naist-jdic's COPYING and the voice's COPYING before shipping.
2. **Polish and Brazilian Portuguese with RHVoice built without MAGE**, after checking both points above (one
   engine for both).
3. **Ukrainian:** ask RHVoice's maintainers for the licences, or wait for issue #885.
4. **Greek (and European Portuguese):** our own HTS voice from CSS10, on a stronger computer.

Each engine added is another to fit in memory beside SVOX; hts_engine (1) is small, RHVoice (2) larger.

## Decided (user, 2026-12-31)
- **Japanese is built first** (Open JTalk + hts_engine): built 2026-12-31, see "Japanese" below.
- **Polish and Brazilian Portuguese: later.** To work out then: (1) does RHVoice build and speak without MAGE
  (its GPL-3 part), and how big is it then; (2) the licences of RHVoice's Polish and Portuguese *language data*
  (the text rules, separate from the voices; issue #885 lists Polish's as GPL notices only), or ask the
  maintainers; (3) whether hts_engine, once in for Japanese, could serve these voices instead of a second engine
  (RHVoice's voice files are its own format, so probably not without converting them).

## Japanese (built 2026-12-31)

`firmware/os/speech_ja.c`, the seventh voice (`ja-JP`) in `os/speech.c`: everything that reads aloud
(Reader, Bible, Speak Aloud, the screen reader, card apps' `pda_speech_*`) gets it. **Untested on hardware.**

- **Files** in the card's `PDA/voices`, made on a computer by Almanac Desktop's **File ▸ Add Japanese Voice** (2026-12-31; its
  `src/voices.cpp`, the same bytes) or `tools/getvoices.py DIR ja-JP` (not on the device:
  two archives from SourceForge, 104 MB once packed): `ja-JP_dic.bin` (the dictionary packed as "AJDC": MeCab's
  `sys.dic`, `unk.dic`, `matrix.bin` and `char.bin`, each at a 4 KB boundary), `ja-JP_m001.htsvoice` and
  `ja-JP_COPYING.txt`. Settings ▸ Voices lists Japanese and says to copy it from a computer; it can be deleted
  there.
- **The steps**, a piece (a clause, cut at 、。！？, line ends and spaces between Japanese letters) at a time:
  1. Open JTalk's `text2mecab` (full-width letters and digits).
  2. `os/jmorph.c` in MeCab's place: the same lattice and costs, read from the card through a cache of
     96 pages of 2 KB, a character per step. Its words are MeCab's to the letter (`tests/unit/test_jmorph.c`,
     28 sentences).
  3. A breath (、) after a particle once a breath group passes 20 morae: the voice was trained on short
     groups, and past them its sound lengths go wild (Open JTalk itself makes 78 s of a 15 s sentence
     without punctuation).
  4. Open JTalk's NJD steps and labels, then hts_engine's states and parameters in **runs** of about 28
     sounds (2 s), cut at a pause or where an accent phrase starts, so a run's work stays bounded. A run is
     also held to 700 frames (3.5 s, cut shorter where its sounds' own lengths fit), and one whose sounds
     average over 150 ms (nonsense lengths: a 20-digit number, where no breath can go) is made again faster,
     to normal lengths. So any text fits the memory.
  5. The parameters themselves (the costly part) a few dimensions per step (67 in all), not in one go: the
     longest step is about 8 ms in the simulator's debug build (38 ms before; about 45 ms on the RP2350 by
     `os/bench.c`'s factor of 5.5), the whole about 8 % of real time (about 45 % on the RP2350: it keeps up).
  6. hts_engine's vocoder a frame (5 ms) at a time into speech.c's ring, at 16 kHz (frequency warping 0.42
     for 16 kHz; the voice is 48 kHz).
- **Same sound as Open JTalk**: in double precision (the simulator) a sentence said in one run gives Open
  JTalk 1.11's own samples exactly (`tests/unit/test_speech_ja.c` against `tests/data/ja/sound_ref.txt`); in
  float (the device, `PDA_HTS_FLOAT`: the RP2350 has no double unit) the same length and loudness within 0.1 %.
  Both tests need `PDA_JA_DIC` naming a `ja-JP_dic.bin` and skip without it. The test also says odd text
  (emoji, broken UTF-8, other scripts, half-width kana, long runs, random bytes): it passes under AddressSanitizer
  and UBSan in the float build.
- **Memory** (measured in float): the voice 1.45 MB once read (read from the card a section at a time, never
  whole), the dictionary's cache and lattice 340 KB, a run's work up to 1.34 MB: about 3.2 MB with speech.c's
  state. Only the 340 KB must lie together; the rest comes in small pieces from up to three regions, so on the
  8 MB board it fits in the app's memory plus what the Lua arena and the index cache lend (3.5 MB in all, when
  no Lua app runs and the app uses little of its heap). The 16 MB board has room in the app's memory alone.
  Running out inside the libraries (neither checks malloc) jumps back out and closes the voice rather than
  crashing.
- **Words**: Japanese has no spaces, so a piece stands for the word in `SPEECH_EV_WORD` (the clause being said
  is highlighted, not each word).
- **Flash** about 80 KB of code; 160 bytes of SRAM.
- **To check on the board** (the bring-up's `speech-ja` line, `docs/bringup.md`): whether it keeps up and how
  long its steps really are, the card's
  speed for the dictionary's pages, and how it sounds through the speaker. Japanese text the dictionary lacks
  (new names, English words) is read as MeCab would, often letter by letter.
- **Fuzz tests** (`tests/fuzz/fuzz_ja.c`, `tools/fuzz.sh SECONDS ja`, seeds from `tools/mkfuzzseeds_ja.py`):
  damaged dictionary files; with `PDA_JA_DIC` set, any text through the dictionary, any text said (to 2 s of
  sound), and damaged voice files. The first runs found two places where hts_engine indexed with a negative
  `size_t` (its README's change 6).

## Made on the other core (2026-12-31)

Every voice's sound (Pico's and Japanese) is made by a **worker** on the processor's other core: `hal_worker_start`
(`hal.h`, HAL_VERSION 8), on the RP2350 a FreeRTOS task on core 1 beside the radio's (`port_task` with
`PORT_PRIO_WORK`), in the simulator a thread. The OS's loop only queues text, moves sound from the ring to the
output and follows the word heard, so the screen never waits for a voice, however long its step (Japanese's
parameters, a word lookup on a slow card). Two locks (`os/speech.c`'s first comment): `s_eng`, held by the worker
for each step and by the loop to reset or close the engine, then `s_mx`, held for a moment by either side for
what both share (the parts, the text, the ring's count, the word marks); the engines run without `s_mx`, on a
copy of their text, and the news is posted after it is let go.

- **Stack**: 20 KB of SRAM (FreeRTOS's heap grew from 112 to 132 KB): the most used, measured with a painted
  stack in the simulator's 64-bit build, was 16 KB for Japanese (Open JTalk keeps 1 KB buffers on it) and 8.4 KB
  for Pico; 32-bit code needs less. `configCHECK_FOR_STACK_OVERFLOW` 2 catches an overflow on the device.
- **Without a worker** (the simulator's headless scripts, so their pictures come out the same every time; the
  unit tests; a port that cannot start one) all of it runs in the loop as before, a few ms a tick.
  `PDA_SIM_WORKER=1` gives headless scripts the worker too (`ui.readaloud`'s pictures then differ: its virtual
  clock runs ahead of the thread), `PDA_SIM_WORKER=0` takes it from the window.
- Checked in the simulator with the window's real clock: Reader reading English and Japanese, the word heard
  following; ThreadSanitizer (`-fsanitize=thread`). **On the board:** that both cores run it (the bring-up's
  `speech` lines show the time), the stack's real high-water mark (`uxTaskGetStackHighWaterMark`), and that the
  radio still keeps up beside it.

## Sources
- RHVoice licence page: https://github.com/RHVoice/RHVoice/blob/master/doc/en/License.md
- RHVoice issue #885 (voice and language data licences): https://github.com/RHVoice/RHVoice/issues/885
- Natan voice (CC0): https://github.com/RHVoice/natan-pol
- Arch's RHVoice package (per-voice licences as packaged): https://raw.githubusercontent.com/archlinux/svntogit-community/packages/rhvoice/trunk/PKGBUILD
- Open JTalk: https://sourceforge.net/projects/open-jtalk/ (dictionary and HTS voice files there)
- hts_engine API: https://hts-engine.sourceforge.net
- naist-jdic (Debian's description of its licence): https://sources.debian.org/copyright/license/mecab-naist-jdic/0.6.3-20100801-1
- CSS10: https://github.com/Kyubyong/CSS10
- Greek resources (Xydas, University of Athens): https://cgi.di.uoa.gr/~gxydas/en/resources.shtml
