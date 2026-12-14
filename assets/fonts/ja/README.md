# The Japanese font

`ja.font` has the kana, the kanji and the signs of JIS X 0208 (6,760 characters) in the four sizes of the
UI fonts. It is made by `tools/jafont.py` (its first comment has the format) from:

- **M+ BITMAP FONTS 2.2.4** by COZ: 10 dots (small), 12 dots (standard, and the bold one made from it). Free to
  use, copy and distribute, modified or not, commercially or not: `LICENSE-mplus.txt`.
- **Shinonome fonts 0.9.11** by the Electronic Font Open Laboratory: 16 dots (large). Public domain:
  `LICENSE-shinonome.txt`.

Both as packed by Debian (`xfonts-mplus`, `xfonts-shinonome`). These are the only characters on the device
that are not drawn by us.
