#!/usr/bin/env python3
"""Fetches voices for Read Aloud (os/speech.h) into a card's PDA/voices folder.

SVOX Pico's: each language two files (text analysis and sound), Apache-2.0, from the Pico
sources at a fixed commit; each is checked against its SHA-256 below. US English is also in
assets/voices.

Japanese (ja-JP, 2026-12-31; os/speech_ja.c): Open JTalk's dictionary (naist-jdic, BSD; a
23.6 MB download) packed into one file for os/jmorph.c, ja-JP_dic.bin (107 MB on the card),
and the NIT ATR503 M001 voice (CC BY 3.0), ja-JP_m001.htsvoice, with both licences in
ja-JP_COPYING.txt. The downloads are checked against their SHA-256.

    tools/getvoices.py DEST [en-US en-GB de-DE es-ES fr-FR it-IT ja-JP | all]

DEST is the card's PDA/voices folder (or the simulator's sim-data/sd/PDA/voices). Without
languages: SVOX's six ("all" too; Japanese only when named, for its size). Files already there
with the right contents are kept.
"""
import hashlib
import io
import os
import struct
import sys
import tarfile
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

# Japanese: Open JTalk's files on SourceForge (its /download links redirect to a mirror)
JA_DIC = ("https://sourceforge.net/projects/open-jtalk/files/Dictionary/open_jtalk_dic-1.11/"
          "open_jtalk_dic_utf_8-1.11.tar.gz/download",
          "33e9cd251bc41aa2bd7ca36f57abbf61eae3543ca25ca892ae345e394cb10549")
JA_VOICE = ("https://sourceforge.net/projects/open-jtalk/files/HTS%20voice/hts_voice_nitech_jp_atr503_m001-1.05/"
            "hts_voice_nitech_jp_atr503_m001-1.05.tar.gz/download",
            "2e555c88482267b2931c7dbc7ecc0e3df140d6f68fc913aa4822f336c9e0adfc")
JA_PARTS = ("sys.dic", "unk.dic", "matrix.bin", "char.bin")   # os/jmorph.h's order
JA_FILES = ("ja-JP_dic.bin", "ja-JP_m001.htsvoice", "ja-JP_COPYING.txt")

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


def download(url, sha):
    # SourceForge serves an HTML page to some clients: ask as a plain downloader
    req = urllib.request.Request(url, headers={"User-Agent": "Wget/1.21"})
    with urllib.request.urlopen(req, timeout=300) as r:
        data = r.read()
    if hashlib.sha256(data).hexdigest() != sha:
        sys.exit(f"getvoices: {url}: not the expected file (SHA-256 differs); nothing written")
    return data


def pack_ja(parts):
    """jmorph.h's file: "AJDC", version 1, the count, then (name[8], offset, size) a part, each
    part at a 4 KB boundary."""
    head = 16 + 16 * len(JA_PARTS)
    out = bytearray(b"AJDC" + struct.pack("<III", 1, len(JA_PARTS), 0))
    at = (head + 4095) & ~4095
    table, body = bytearray(), bytearray()
    for name in JA_PARTS:
        data = parts[name]
        table += name.split(".")[0].encode().ljust(8, b"\0")
        table += struct.pack("<II", at, len(data))
        pad = at - head - len(body)
        body += b"\0" * pad + data
        at = (at + len(data) + 4095) & ~4095
    return bytes(out + table + body)


def write(path, data):
    tmp = path + ".part"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)
    print(f"getvoices: {os.path.basename(path)} ({len(data) // 1024} KB)")


def fetch_ja(dest):
    if all(os.path.exists(os.path.join(dest, n)) for n in JA_FILES):
        print("getvoices: ja-JP already there")
        return
    print("getvoices: ja-JP: downloading Open JTalk's dictionary (23.6 MB) and voice")
    parts, copying = {}, []
    with tarfile.open(fileobj=io.BytesIO(download(*JA_DIC)), mode="r:gz") as t:
        for m in t.getmembers():
            base = os.path.basename(m.name)
            if m.isfile() and (base in JA_PARTS or base == "COPYING"):
                data = t.extractfile(m).read()
                if base == "COPYING":
                    copying.append(("The dictionary (naist-jdic, from Open JTalk 1.11)", data))
                else:
                    parts[base] = data
    missing = [p for p in JA_PARTS if p not in parts]
    if missing:
        sys.exit(f"getvoices: the dictionary lacks {', '.join(missing)}")
    voice = None
    with tarfile.open(fileobj=io.BytesIO(download(*JA_VOICE)), mode="r:gz") as t:
        for m in t.getmembers():
            base = os.path.basename(m.name)
            if m.isfile() and base.endswith(".htsvoice"):
                voice = t.extractfile(m).read()
            elif m.isfile() and base == "COPYING":
                copying.append(("The voice (HTS voice NIT ATR503 M001 1.05)", t.extractfile(m).read()))
    if voice is None:
        sys.exit("getvoices: the voice's archive has no .htsvoice")
    write(os.path.join(dest, "ja-JP_dic.bin"), pack_ja(parts))
    write(os.path.join(dest, "ja-JP_m001.htsvoice"), voice)
    text = b"Japanese voice for Almanac's Read Aloud: the licences of its parts.\n"
    for title, data in copying:
        text += b"\n==== " + title.encode() + b" ====\n\n" + data
    write(os.path.join(dest, "ja-JP_COPYING.txt"), text)


def main():
    if len(sys.argv) < 2 or sys.argv[1] in ("-h", "--help"):
        print(__doc__)
        return 0 if len(sys.argv) >= 2 else 2
    dest = sys.argv[1]
    langs = sys.argv[2:] or ["all"]
    if "all" in langs:
        langs = list(VOICES)
    for lang in langs:
        if lang not in VOICES and lang != "ja-JP":
            sys.exit(f"getvoices: {lang}? one of {', '.join(VOICES)}, ja-JP or all")
    os.makedirs(dest, exist_ok=True)
    for lang in langs:
        if lang == "ja-JP":
            fetch_ja(dest)
            continue
        for name in VOICES[lang]:
            fetch(name, dest)
    if os.path.exists(NOTICE):
        with open(NOTICE, "rb") as f, open(os.path.join(dest, "NOTICE"), "wb") as o:
            o.write(f.read())
    return 0


if __name__ == "__main__":
    sys.exit(main())
