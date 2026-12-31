# Open JTalk (Japanese text processing)

The Japanese text-to-speech front end by the HTS Working Group (Nagoya Institute of Technology),
under the Modified BSD licence (`COPYING`). Used by `firmware/os/speech_ja.c` (2026-12-31) to
turn Japanese text into the sounds, accents and pauses that hts_engine (`third_party/hts-engine`)
makes into speech.

- Source: Open JTalk 1.11 (open-jtalk.sourceforge.net, `open_jtalk-1.11.tar.gz`): the folders
  `text2mecab`, `mecab2njd`, `njd`, `njd_set_*`, `njd2jpcommon` and `jpcommon`, with their UTF-8
  rule headers only.
- Not vendored: its MeCab (the morphological analyser: our own `firmware/os/jmorph.c` reads the
  same dictionary from the card, a page at a time, and gives the same words; checked against
  MeCab's own by `tests/unit/test_jmorph.c`) and its program `bin/open_jtalk.c` (`speech_ja.c`
  does its steps).
- The dictionary (naist-jdic as Open JTalk 1.11 ships it, Modified BSD: NAIST and the UniDic
  Consortium) is data on the card, packed by `tools/getvoices.py` into `ja-JP_dic.bin`.
- Built with `CHARSET_UTF_8`, without our warning flags, `firmware/os/speech_ja_alloc.h` put first
  in each file (its allocations go to the voice's own memory).

## Changes made here (marked "Almanac" in the files)

1. `njd_node.c` (`NJDNode_insert`) and `njd_set_long_vowel.c` (`detect_byte`): `exit(1)` on a
   case that cannot happen became a return (a device does not stop).
2. The `*_rule_utf_8.h` headers: their tables of strings are `const char *const`, so they stay in
   flash rather than taking 3 KB of the device's RAM.

Nothing else differs from the source.
