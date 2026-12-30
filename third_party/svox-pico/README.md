# SVOX Pico (text to speech)

The text-to-speech engine of Android's Pico TTS, by SVOX AG, published by the Android Open
Source Project under the Apache License 2.0 (`NOTICE`, which carries its text). Used by
`firmware/os/speech.c` for Reader's Read Aloud.

- Source: the `pico/lib` folder of github.com/naggety/picotts at commit
  `21089d223e177ba3cb7e385db8613a093dff74b5` (2021-05-06), a copy of AOSP's
  `platform/external/svox` with build fixes.
- Vendored: the `.c` and `.h` files only (no submodule: the repository is 88 MB with its
  Android apps and voices).
- The voices (`pico/lang/*.bin`, the same licence) are data on the SD card, not code:
  `assets/voices` has US English, `tools/getvoices.py` fetches the others.

## Changes made here (Apache 2.0 §4(b) asks for them to be marked)

1. `picopal.c`: the stdio file functions are left out when `PICOPAL_ALMANAC_FS` is defined;
   `firmware/os/speech_pal.c` provides them on the OS's file system.
2. `picopltf.h`: the byte order comes from the compiler's `__BYTE_ORDER__` when it has one
   (a bare-metal C library has no `endian.h`).

3. `picodata.c` / `.h`: `picodata_mark_hook`, called with a `<mark name="..."/>`'s name as it
   reaches the sound output (where Pico dropped it), in step with the samples: `speech.c`
   puts one before each word to know the word heard (2026-12-29).

All are marked "Almanac" in the files. Nothing else differs from the source.
