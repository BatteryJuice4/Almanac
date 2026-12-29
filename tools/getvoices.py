#!/usr/bin/env python3
"""Fetches SVOX Pico voices for Read Aloud (os/speech.h) into a card's PDA/voices folder.

Each language is two files (text analysis and sound), Apache-2.0, from the Pico sources at a
fixed commit; each is checked against its SHA-256 below. US English is also in assets/voices.

    tools/getvoices.py DEST [en-US en-GB de-DE es-ES fr-FR it-IT | all]

DEST is the card's PDA/voices folder (or the simulator's sim-data/sd/PDA/voices). Without
languages: all six. Files already there with the right contents are kept.
"""
import hashlib
import os
import sys
import urllib.request

BASE = ("https://raw.githubusercontent.com/naggety/picotts/"
        "21089d223e177ba3cb7e385db8613a093dff74b5/pico/lang/")

VOICES = {
    "en-US": ("en-US_ta.bin", "en-US_lh0_sg.bin"),
    "en-GB": ("en-GB_ta.bin", "en-GB_kh0_sg.bin"),
    "de-DE": ("de-DE_ta.bin", "de-DE_gl0_sg.bin"),
    "es-ES": ("es-ES_ta.bin", "es-ES_zl0_sg.bin"),
    "fr-FR": ("fr-FR_ta.bin", "fr-FR_nk0_sg.bin"),
    "it-IT": ("it-IT_ta.bin", "it-IT_cm0_sg.bin"),
}

SHA256 = {
    "de-DE_gl0_sg.bin": "39147b816d08bbbe64b23797804cf691a761ab73a7689ca9e2b6f87ace722654",
    "de-DE_ta.bin": "df292826754713d5efb6c95d60582c17753e95856b4c735c3150db722b2c218a",
    "en-GB_kh0_sg.bin": "8f9f5d13a920a9f3371517178d42ce89b835f1e587760c2db280beb593c388fa",
    "en-GB_ta.bin": "57998f6423236dea25cd572a73b13f371e64155840e31b571eba7fca0b521b7e",
    "en-US_lh0_sg.bin": "d6946526696d9eb085f7b23b1fbdf7a9986caca658b645e9eb73c6514fd4789d",
    "en-US_ta.bin": "3a2a4d23de2a44dbbff50f69dcb9486be53b6d0a871d77cdc35f45c3e25e82aa",
    "es-ES_ta.bin": "b18c60baf249466bf8785d333d8cb4cf1f6b62e5545986f621c66568f1851961",
    "es-ES_zl0_sg.bin": "82e724d3c788767ec95f0d22b0ab738e677ad397f26ec0bbbf2c07aafdf29000",
    "fr-FR_nk0_sg.bin": "85e2d63cf9f5522ea2a483d25ddd1cb0c6bfeecc39c92884aecfe7d3f179837a",
    "fr-FR_ta.bin": "d9da5eb3cd7aac7071ab8ff7fee8d716f58572ee5393c1f0a8db946d6bf32f97",
    "it-IT_cm0_sg.bin": "c48be4dc1f5a3c77a3dc4c8a457949b69bc433d674fac4fac91d49c01770e7e4",
    "it-IT_ta.bin": "9b243c3470660293691d0d4e000901d7c5d0fa71976b33986e92e93a860ade33",
}

NOTICE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "voices", "NOTICE")


def digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 16), b""):
            h.update(block)
    return h.hexdigest()


def fetch(name, dest):
    path = os.path.join(dest, name)
    if os.path.exists(path) and digest(path) == SHA256[name]:
        print(f"getvoices: {name} already there")
        return
    req = urllib.request.Request(BASE + name, headers={"User-Agent": "Almanac-getvoices"})
    with urllib.request.urlopen(req, timeout=60) as r:
        data = r.read()
    if hashlib.sha256(data).hexdigest() != SHA256[name]:
        sys.exit(f"getvoices: {name}: not the expected file (SHA-256 differs); nothing written")
    tmp = path + ".part"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)
    print(f"getvoices: {name} ({len(data) // 1024} KB)")


def main():
    if len(sys.argv) < 2 or sys.argv[1] in ("-h", "--help"):
        print(__doc__)
        return 0 if len(sys.argv) >= 2 else 2
    dest = sys.argv[1]
    langs = sys.argv[2:] or ["all"]
    if "all" in langs:
        langs = list(VOICES)
    for lang in langs:
        if lang not in VOICES:
            sys.exit(f"getvoices: {lang}? one of {', '.join(VOICES)} or all")
    os.makedirs(dest, exist_ok=True)
    for lang in langs:
        for name in VOICES[lang]:
            fetch(name, dest)
    if os.path.exists(NOTICE):
        with open(NOTICE, "rb") as f, open(os.path.join(dest, "NOTICE"), "wb") as o:
            o.write(f.read())
    return 0


if __name__ == "__main__":
    sys.exit(main())
