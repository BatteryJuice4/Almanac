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
