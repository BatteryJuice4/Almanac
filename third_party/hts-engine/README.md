# hts_engine API (speech from HMM voices)

The HMM-based speech synthesis engine by the HTS Working Group (Nagoya Institute of Technology),
under the Modified BSD licence (`COPYING`). Used by `firmware/os/speech_ja.c` to make the sound of
Japanese read aloud from the NIT ATR503 M001 voice (2026-12-31).

- Source: hts_engine API 1.10 (hts-engine.sourceforge.net, `hts_engine_API-1.10.tar.gz`), its
  `lib/` and `include/` files.
- Vendored: the `.c` and `.h` files and `COPYING`; built with `AUDIO_PLAY_NONE` (no sound device:
  the OS plays the samples) and `HTS_ALMANAC`, without our warning flags (`firmware/speech.cmake`).
- Memory: every file is compiled with `firmware/os/speech_ja_alloc.h` put first, so its `malloc`
  and friends go to the voice's own memory; `PDA_HTS_FLOAT` (the device) also computes in float.

## Changes made here (marked "Almanac" in the files)

1. `HTS_misc.c`, under `HTS_ALMANAC`: the voice file is read from the OS's file system a little at
   a time (`HTS_almanac_open` / `_pread` / `_close` in `speech_ja.c`): a new file type `HTS_PART`
   is a window of the open file read through a 512-byte buffer, and `HTS_fopen_from_fp` gives a
   window in place of a copy of the section. The device keeps no buffer of the whole file (1.2 MB)
   nor of its biggest section (750 KB).
2. `HTS_misc.c`: `HTS_error` no longer calls `exit()` (a device does not stop); the caller sees the
   failure, and `speech_ja.c` catches running out of memory itself.
3. `HTS_misc.c`: `HTS_ftell` uses `ftell` under `HTS_ALMANAC` (newlib's `fpos_t` has no `__pos`).
4. `HTS_pstream.c`, `HTS_sstream.c`: the arrays of window coefficients were sized with
   `sizeof(double)` for an array of pointers; now `sizeof(double *)` (the same where both are
   8 bytes, too small for a float build on a 64-bit PC).

5. `HTS_pstream.c`, `HTS_hidden.h`, under `HTS_ALMANAC`: `HTS_PStreamSet_create` only sets up, and
   `HTS_PStreamSet_almanac_mlpg_step` solves one dimension of one stream per call, in the original
   order (the same numbers), so `speech_ja.c` spreads a run's parameters over several short steps.
6. `HTS_model.c`, `HTS_hidden.h`: `HTS_ModelSet_get_window_coefficient` takes the coefficient's
   index as `int`, as `HTS_SStreamSet_get_window_coefficient` does: it is negative (the window's
   left side), and as `size_t` it reached the array only by the pointer wrapping round (undefined
   behaviour; found by `tests/fuzz/fuzz_ja.c`, 2026-12-31). The same in `HTS_pstream.c`'s
   `HTS_PStream_calc_wuw_and_wum`: `j - shift` with `j` a `size_t`, now `(int) j - shift`.

Nothing else differs from the source.
