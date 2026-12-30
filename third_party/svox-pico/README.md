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

1. `picopal.c`: the stdio file functions, and the memory protection ones (`picopal_mpr_*`), are
   left out when `PICOPAL_ALMANAC_FS` is defined; `firmware/os/speech_pal.c` provides them on the
   OS's file system and memory (the latter since 2026-12-30).
2. `picopltf.h`: the byte order comes from the compiler's `__BYTE_ORDER__` when it has one
   (a bare-metal C library has no `endian.h`).

3. `picodata.c` / `.h`: `picodata_mark_hook`, called with a `<mark name="..."/>`'s name as it
   reaches the sound output (where Pico dropped it), in step with the samples: `speech.c`
   puts one before each word to know the word heard (2026-12-29).

4. `picoctrl.c`: the engine's working memory (`PICOCTRL_DEFAULT_ENGINE_SIZE`) is allocated with
   `picoos_allocProtMem` rather than from the system pool, so with memory protection on
   (`pico_initialize_priv`) it is a block the OS places, as the voice files are: on a board with
   little memory they go where nothing else needs memory while it reads (2026-12-30).

All are marked "Almanac" in the files. Nothing else differs from the source.
