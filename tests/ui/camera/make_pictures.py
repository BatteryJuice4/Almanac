#!/usr/bin/env python3
"""Makes the simulated camera's test pictures (sim/camera_fake.c): NAME.png for the
viewfinder and NAME.jpg (baseline) as the photo. Original drawings; run from anywhere:
    python3 tests/ui/camera/make_pictures.py
Needs Pillow; the poster's QR code needs `qrencode`."""
import os
import subprocess
import tempfile

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))


def still_life():
    """A table by a window: a jug, two apples and a book, with soft shading."""
    w, h = 640, 480
    im = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):  # wall: light at the top, darker down
        g = int(225 - y * 70 / h)
        d.line([(0, y), (w, y)], fill=(g, g - 5, g - 15))
    d.rectangle([380, 40, 600, 250], fill=(245, 245, 240), outline=(90, 80, 70), width=8)  # window
    d.line([(490, 40), (490, 250)], fill=(90, 80, 70), width=6)
    d.line([(380, 145), (600, 145)], fill=(90, 80, 70), width=6)
    for y in range(330, h):  # table
        g = int(150 - (y - 330) * 60 / (h - 330))
        d.line([(0, y), (w, y)], fill=(g, g - 30, g - 60))
    d.ellipse([110, 160, 250, 360], fill=(70, 90, 140))  # jug body
    d.rectangle([150, 120, 210, 190], fill=(70, 90, 140))  # neck
    d.arc([220, 190, 290, 290], -90, 90, fill=(50, 65, 105), width=12)  # handle
    d.ellipse([140, 190, 175, 300], fill=(140, 160, 210))  # highlight
    d.ellipse([290, 290, 370, 365], fill=(200, 40, 40))  # apples
    d.ellipse([350, 300, 420, 368], fill=(120, 170, 60))
    d.line([(330, 292), (338, 270)], fill=(80, 50, 20), width=4)
    d.polygon([(430, 360), (600, 330), (630, 360), (460, 395)], fill=(230, 220, 190))  # book
    d.polygon([(460, 395), (630, 360), (630, 375), (460, 410)], fill=(150, 60, 50))
    return im


def poster():
    """A notice on a board with a QR code (the Wi-Fi code the screenshot test scans)."""
    w, h = 640, 480
    im = Image.new("RGB", (w, h), (120, 95, 70))
    d = ImageDraw.Draw(im)
    for x in range(0, w, 7):  # cork
        d.line([(x, 0), (x + 40, h)], fill=(130, 104, 78))
    d.rectangle([150, 30, 490, 450], fill=(250, 250, 245), outline=(60, 60, 60), width=3)
    for i, y in enumerate((60, 80, 100)):  # "text" lines
        d.rectangle([180, y, 460 - i * 60, y + 10], fill=(40, 40, 40))
    with tempfile.TemporaryDirectory() as tmp:
        qr = os.path.join(tmp, "qr.png")
        subprocess.run(["qrencode", "-o", qr, "-s", "8", "-m", "2",
                        "WIFI:T:WPA;S:Cafe Corner;P:espresso42;;"], check=True)
        code = Image.open(qr).convert("RGB")
        code = code.resize((260, 260), Image.NEAREST)
        im.paste(code, (190, 150))
    d.rectangle([180, 425, 400, 435], fill=(40, 40, 40))
    return im


def main():
    for name, im in (("still_life", still_life()), ("poster", poster())):
        im.save(os.path.join(HERE, name + ".png"), optimize=True)
        im.save(os.path.join(HERE, name + ".jpg"), quality=80, progressive=False)
    # a progressive JPEG (Photos cannot show these) and a damaged one
    still_life().save(os.path.join(HERE, "progressive.jpg"), quality=70, progressive=True)
    data = open(os.path.join(HERE, "still_life.jpg"), "rb").read()
    open(os.path.join(HERE, "damaged.jpg"), "wb").write(data[: len(data) // 3])


if __name__ == "__main__":
    main()
