#!/usr/bin/env python3
"""mkpictures.py: the Pictures example's own drawing (sdk/examples/pictures.pda/images/
hills.png): an original greyscale landscape, sky to foreground, drawn with Pillow."""
import math

from PIL import Image, ImageDraw

W, H = 480, 320
im = Image.new("L", (W, H))
d = ImageDraw.Draw(im)
for y in range(H):  # the sky, lighter towards the horizon
    d.line([(0, y), (W, y)], fill=int(150 + 90 * min(1, y / 200)))
d.ellipse([340, 40, 400, 100], fill=250, outline=200)  # the sun
for i, (base, amp, freq, shade) in enumerate(
        ((190, 30, 0.012, 170), (225, 24, 0.02, 120), (262, 18, 0.03, 70))):
    pts = [(x, base - amp * math.sin(x * freq + i * 1.7) - 8 * math.sin(x * freq * 3.1))
           for x in range(0, W + 1, 4)]
    d.polygon(pts + [(W, H), (0, H)], fill=shade)
for k in range(9):  # a path winding down to the front
    y = 250 + k * 8
    d.ellipse([200 - k * 6 + 20 * math.sin(k), y, 240 + k * 6 + 20 * math.sin(k), y + 10], fill=210)
for x, y, s in ((60, 236, 1.0), (100, 244, 1.3), (400, 240, 1.1), (430, 250, 1.4)):  # trees
    d.polygon([(x, y - 40 * s), (x - 14 * s, y), (x + 14 * s, y)], fill=30)
    d.rectangle([x - 2, y, x + 2, y + 8 * s], fill=20)
im.save("sdk/examples/pictures.pda/images/hills.png", optimize=True)
print("mkpictures: hills.png")
