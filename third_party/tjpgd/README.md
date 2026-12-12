# TJpgDec R0.03 (ChaN)

Tiny JPEG Decompressor, from <http://elm-chan.org/fsw/tjpgd/> (archive `tjpgd3.zip`,
downloaded 2026-12-05). Only `tjpgd.c` and `tjpgd.h` are kept, unchanged except for line
endings (converted to LF) and one condition in `tjpgd.h`: MinGW on Windows has `stdint.h`, so it is
used there too. The configuration `tjpgdcnf.h` is ours, in `firmware/drivers/`.

License (from the top of `tjpgd.c`): free software, no warranty; no restriction on use;
use, modify and redistribute for personal, non-profit or commercial products; source
redistributions must keep the copyright notice. Recorded in `docs/third-party.md`.

Used by `os/jpeg.c` (the Photos app).
