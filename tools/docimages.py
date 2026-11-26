#!/usr/bin/env python3
"""docimages.py: the SDK docs' screenshots, taken from the screenshot tests' references.

Every image in sdk/docs/src/img/ comes from tests/ui/ref/ (made by the simulator, never
by hand) as listed in sdk/docs/images.txt:

    <name>.png   <reference name without .png>   [app | full | X,Y,W,H]   [scale]

`app` (the default) crops the 240 x 240 app area, `full` keeps the whole screen,
X,Y,W,H crops a rectangle; scale (default 2) enlarges with whole pixels so the 1-bit art
stays sharp. The images are generated (and git-ignored): tools/docs.sh runs this before
mdBook.

    tools/docimages.py           write sdk/docs/src/img/
    tools/docimages.py --check   (a ctest) every listed reference exists, and every
                                 img/... the chapters use is listed; needs no Pillow
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(ROOT, "sdk", "docs")
REF = os.path.join(ROOT, "tests", "ui", "ref")
OUT = os.path.join(DOCS, "src", "img")


def entries():
    out = []
    with open(os.path.join(DOCS, "images.txt")) as f:
        for n, line in enumerate(f, 1):
            line = line.split("#", 1)[0].split()
            if not line:
                continue
            if len(line) < 2 or len(line) > 4 or not line[0].endswith(".png"):
                sys.exit(f"images.txt:{n}: expected NAME.png REF [crop] [scale]")
            crop = line[2] if len(line) > 2 else "app"
            scale = int(line[3]) if len(line) > 3 else 2
            out.append((n, line[0], line[1], crop, scale))
    return out


def used_images():
    used = {}
    for d, _, files in os.walk(os.path.join(DOCS, "src")):
        for fn in files:
            if fn.endswith(".md"):
                p = os.path.join(d, fn)
                for m in re.finditer(r"img/([A-Za-z0-9_.-]+\.png)", open(p).read()):
                    used.setdefault(m.group(1), os.path.relpath(p, ROOT))
    return used


def check():
    ok = True
    listed = set()
    for n, name, ref, crop, scale in entries():
        listed.add(name)
        if not os.path.exists(os.path.join(REF, ref + ".png")):
            print(f"images.txt:{n}: no reference tests/ui/ref/{ref}.png")
            ok = False
        if crop not in ("app", "full") and not re.fullmatch(r"\d+,\d+,\d+,\d+", crop):
            print(f"images.txt:{n}: bad crop '{crop}'")
            ok = False
    for name, where in sorted(used_images().items()):
        if name not in listed:
            print(f"{where}: img/{name} is not in sdk/docs/images.txt")
            ok = False
    return ok


def generate():
    from PIL import Image

    os.makedirs(OUT, exist_ok=True)
    for _, name, ref, crop, scale in entries():
        im = Image.open(os.path.join(REF, ref + ".png")).convert("RGB")
        if crop == "app":
            im = im.crop((0, 0, 240, 240))
        elif crop != "full":
            x, y, w, h = map(int, crop.split(","))
            im = im.crop((x, y, x + w, y + h))
        if scale != 1:
            im = im.resize((im.width * scale, im.height * scale), Image.NEAREST)
        im.save(os.path.join(OUT, name), optimize=True)
    print(f"docimages: {len(entries())} images in {os.path.relpath(OUT, ROOT)}")


if __name__ == "__main__":
    if not check():
        sys.exit(1)
    if "--check" not in sys.argv:
        generate()
