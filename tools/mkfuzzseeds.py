#!/usr/bin/env python3
"""Starting inputs for tests/fuzz/fuzz_readers.c, from the repository's own test files.

Each seed is the reader's number (a byte) and an input it reads. Usage: tools/mkfuzzseeds.py OUTDIR
"""
import glob
import gzip
import io
import os
import struct
import sys
import zipfile
import zlib

R = ["json", "mime", "inflate", "gzip", "nmea", "sms", "qr", "ndef", "wx", "http", "cookie", "vt",
     "telnet", "mesh", "link", "fwimg", "store", "macro", "tz", "todo", "png", "zip",
     "jpeg", "wav", "media", "adpcm", "vcf", "ics", "rrule", "expense", "book", "beam", "irlink",
     "module", "pkg", "native", "linksec"]
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
count = 0


def seed(reader, data, limit=200_000):
    global count
    if isinstance(data, str):
        data = data.encode()
    data = data[:limit]
    with open(os.path.join(out, f"{reader}-{count}"), "wb") as f:
        f.write(bytes([R.index(reader)]) + data)
    count += 1


def files(*patterns):
    for p in patterns:
        for f in sorted(glob.glob(os.path.join(ROOT, p), recursive=True))[:12]:
            with open(f, "rb") as h:
                yield h.read()


for d in files("sdk/examples/*.pda/manifest.json", "tests/ui/game/*.pda/*.tmj"):
    seed("json", d)
for d in files("tests/ui/mail/*.eml"):
    seed("mime", d)
text = b"".join(files("sdk/examples/tally.pda/main.lua"))
seed("inflate", zlib.compress(text)[2:-4])
seed("gzip", gzip.compress(text))
seed("nmea", "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r\n"
              "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n")
seed("sms", "07911326040000F0040B911346610089F60000208062917314080CC8F71D14969741F977FD07")
seed("qr", "WIFI:T:WPA;S:Home;P:secret;;")
seed("qr", "MECARD:N:Smith,Ann;TEL:5551234;EMAIL:ann@example.org;;")
seed("ndef", bytes([0xD1, 0x01, 0x0C, 0x55, 0x04]) + b"example.org/")
seed("ndef", bytes([0x03, 0x11, 0xD1, 0x01, 0x0D, 0x54, 0x02]) + b"enHello there" + bytes([0xFE]))
for k in range(9):
    seed("wx", bytes([k]) + b'{"properties":{"timeseries":[{"time":"2027-01-01T00:00:00Z","data":{"instant":{"details":{"air_temperature":3.2}}}}]},"list":[],"hourly":{"data":[]}}')
seed("http", b"\x05HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Type: text/plain\r\n\r\n5\r\nhello\r\n0\r\n\r\n")
seed("http", b"\x00HTTP/1.1 301 Moved\r\nLocation: https://example.org/x\r\nContent-Length: 0\r\n\r\n")
seed("cookie", "sid=abc; Path=/; Max-Age=3600; Secure; HttpOnly")
seed("vt", b"\x28\x10\x1b[1;31mred\x1b[0m\r\n\x1b[2J\x1b[10;5Hx\x1b]0;title\x07\x1b[?1049h\xe2\x82\xac")
seed("telnet", bytes([255, 253, 24, 255, 251, 1, 255, 250, 24, 1, 255, 240]) + b"login: ")
seed("mesh", bytes(range(40)))
seed("link", b"GET memos\nuid: 123\nsince: 0\n\nbody")
for d in files("tests/data/update/*/*.fwu"):
    seed("fwimg", d[:4096])
for d in files("tests/**/index.json", "tests/**/catalog.json"):
    seed("store", d)
seed("macro", 'tap control 3 "OK"')
seed("macro", 'app "Memo Pad"')
seed("tz", "EST5EDT,M3.2.0,M11.1.0")
seed("tz", "<+0530>-5:30")
seed("todo", '{"id":"a1","text":"Buy milk","done":false,"priority":2,"due":"2027-01-05","repeat":"FREQ=WEEKLY;BYDAY=MO","parent":"b2"}')
for d in files("tests/unit/png/*.png"):
    seed("png", d, 400_000)
for d in files("tests/ui/epub/*.epub"):
    seed("zip", d, 400_000)
# 2026-12-31: the readers added
for d in files("tests/data/media/*.jpg", "tests/ui/camera/*.jpg"):
    seed("jpeg", d, 400_000)
for d in files("tests/ui/alertsounds/*.wav", "tests/data/media/*.wav"):
    seed("wav", d[:60_000])
media = {"mp3": 0, "opus": 1, "wav": 3}  # a byte picks the file's name, then the file
for f in sorted(glob.glob(os.path.join(ROOT, "tests/data/media/*.*"))):
    ext = f.rsplit(".", 1)[-1]
    if ext in media:
        with open(f, "rb") as h:
            seed("media", bytes([media[ext]]) + h.read(120_000))
seed("adpcm", bytes(range(256)) * 4)
for d in files("tests/ui/records/data/contacts.vcf", "tests/ui/findmany/contacts.vcf"):
    seed("vcf", d)
for d in files("tests/ui/records/data/datebook.ics", "tests/ui/findmany/datebook.ics", "tests/ui/web/town.ics"):
    seed("ics", d)
seed("rrule", "FREQ=MONTHLY;INTERVAL=2;BYDAY=-1FR;UNTIL=20271231T000000Z")
seed("rrule", "FREQ=WEEKLY;BYDAY=MO,WE,FR;COUNT=10")
seed("expense", '2027-01-05,12.50,USD,Meals,Lunch,"with Ann, at noon",Cash')
for d in files("tests/ui/epub/*.html"):  # a byte: even for HTML, odd for EPUB; then the book
    seed("book", b"\x00" + d)
for d in files("tests/ui/epub/*.epub"):
    seed("book", b"\x01" + d, 400_000)
seed("beam", "PDA-BEAM 1\nkind: memo\ntitle: Shopping\nfrom: Ann\nlength: 9\n\nmilk eggs")
seed("beam", "PDA-BEAM 1\nkind: contact\ntitle: Ann\n\nBEGIN:VCARD\nVERSION:3.0\nFN:Ann\nEND:VCARD\n")
seed("irlink", bytes([0x10]) + b"\xc0\xff\x3f\x00\x01hello\xc1" * 3)


def crc16(b):
    c = 0xFFFF
    for x in b:
        c ^= x << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
    return c


def frame(typ, seq, payload):
    body = struct.pack("<H", len(payload) + 2) + bytes([typ, seq]) + payload
    return b"\xaa" + body + struct.pack("<H", crc16(body))


seed("module", b"".join(frame(t, t, bytes(range(t, t + 24))) for t in range(1, 12)))
pkg = io.BytesIO()
with zipfile.ZipFile(pkg, "w", zipfile.ZIP_DEFLATED) as z:
    for f in sorted(glob.glob(os.path.join(ROOT, "tests/data/cuts.pda/**/*"), recursive=True)):
        if os.path.isfile(f):
            z.write(f, os.path.relpath(f, os.path.join(ROOT, "tests/data/cuts.pda")))
seed("pkg", pkg.getvalue())
for f in glob.glob(os.path.join(ROOT, "build-sim/native-*/app*.bin")):  # if the simulator's build made them
    with open(f, "rb") as h:
        seed("native", h.read(200_000))
seed("linksec", struct.pack("<H", 40) + bytes(40) + struct.pack("<H", 3) + b"abc")
print(f"{count} seeds in {out}")
