#!/usr/bin/env python3
"""tools/mkfwu.py: firmware update files for updates over Wi-Fi (docs/firmware-update.md).

  mkfwu.py keygen KEYFILE
      A new Ed25519 key: KEYFILE (the private key, 64 hex digits: keep it secret, never in the
      repository except the test key) and KEYFILE.pub (give its hex to CMake as
      -DPDA_UPDATE_KEY=...).

  mkfwu.py make --key KEYFILE --device DEVICE --version TEXT --build N
                [--notes TEXT | --notes-file FILE] [--date YYYY-MM-DD] [--out DIR]
                (IMAGE.bin | --sim)
      Writes DIR/DEVICE-N.fwu (header + image) and DIR/DEVICE.fwh (the header alone, what a
      device fetches to see what is new). IMAGE.bin is the firmware build's pda.bin; DEVICE is
      what the build calls itself (PDA_FW_DEVICE: "rev0-8" for Rev 0 with 8 MB of PSRAM).
      --sim makes a pretend image for the simulator (sim/fw_sim.c) instead.

  mkfwu.py show FILE [--key KEYFILE.pub]
      Prints a .fwu or .fwh file's manifest, and checks its signature (and image) if given a key.

Needs Python's `cryptography` package.
"""
import argparse
import datetime
import hashlib
import json
import os
import struct
import sys

from cryptography.hazmat.primitives import serialization as ser
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey

MANIFEST_MAX = 4096


def read_hex(path, n):
    text = open(path).read().split()[0]
    raw = bytes.fromhex(text)
    if len(raw) != n:
        sys.exit(f"{path}: not {n * 2} hex digits")
    return raw


def keygen(args):
    k = Ed25519PrivateKey.generate()
    priv = k.private_bytes(ser.Encoding.Raw, ser.PrivateFormat.Raw, ser.NoEncryption())
    pub = k.public_key().public_bytes(ser.Encoding.Raw, ser.PublicFormat.Raw)
    if os.path.exists(args.keyfile):
        sys.exit(f"{args.keyfile} is there already: not replaced")
    fd = os.open(args.keyfile, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write(priv.hex() + "\n")
    with open(args.keyfile + ".pub", "w") as f:
        f.write(pub.hex() + "\n")
    print(f"{args.keyfile} (secret) and {args.keyfile}.pub written")
    print(f"build with -DPDA_UPDATE_KEY={pub.hex()}")


def make(args):
    key = Ed25519PrivateKey.from_private_bytes(read_hex(args.key, 32))
    if args.sim:
        image = f"ALMANAC-SIM build={args.build} version={args.version}\n".encode()
        image += bytes(range(256)) * 16  # something to write and read back
    else:
        image = open(args.image, "rb").read()
    notes = args.notes or ""
    if args.notes_file:
        notes = open(args.notes_file, encoding="utf-8").read().strip()
    name = f"{args.device}-{args.build}.fwu"
    manifest = {
        "device": args.device,
        "version": args.version,
        "build": args.build,
        "size": len(image),
        "sha512": hashlib.sha512(image).hexdigest(),
        "file": name,
        "date": args.date or datetime.date.today().isoformat(),
        "notes": notes,
    }
    text = json.dumps(manifest, ensure_ascii=False, indent=1).encode("utf-8")
    if len(text) > MANIFEST_MAX:
        sys.exit(f"the manifest is {len(text)} bytes, more than {MANIFEST_MAX}: shorten the notes")
    head = b"AFWU" + struct.pack("<I", len(text)) + key.sign(text) + text
    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, name), "wb") as f:
        f.write(head + image)
    with open(os.path.join(args.out, args.device + ".fwh"), "wb") as f:
        f.write(head)
    print(f"{os.path.join(args.out, name)} ({len(image)} bytes of image) and {args.device}.fwh")


def show(args):
    data = open(args.file, "rb").read()
    if data[:4] != b"AFWU":
        sys.exit("not an update file")
    (n,) = struct.unpack("<I", data[4:8])
    sig, text = data[8:72], data[72:72 + n]
    m = json.loads(text)
    print(json.dumps(m, ensure_ascii=False, indent=1))
    image = data[72 + n:]
    if args.key:
        pub = Ed25519PublicKey.from_public_bytes(read_hex(args.key, 32))
        try:
            pub.verify(sig, text)
            print("signature: good")
        except Exception:
            sys.exit("signature: BAD")
    if image:
        good = len(image) == m["size"] and hashlib.sha512(image).hexdigest() == m["sha512"]
        print("image: " + ("good" if good else "BAD"))
        if not good:
            sys.exit(1)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    k = sub.add_parser("keygen")
    k.add_argument("keyfile")
    m = sub.add_parser("make")
    m.add_argument("--key", required=True)
    m.add_argument("--device", required=True)
    m.add_argument("--version", required=True)
    m.add_argument("--build", required=True, type=int)
    m.add_argument("--notes")
    m.add_argument("--notes-file")
    m.add_argument("--date")
    m.add_argument("--out", default=".")
    m.add_argument("--sim", action="store_true")
    m.add_argument("image", nargs="?")
    s = sub.add_parser("show")
    s.add_argument("file")
    s.add_argument("--key")
    args = ap.parse_args()
    if args.cmd == "make" and not args.sim and not args.image:
        ap.error("make needs IMAGE.bin or --sim")
    {"keygen": keygen, "make": make, "show": show}[args.cmd](args)


if __name__ == "__main__":
    main()
