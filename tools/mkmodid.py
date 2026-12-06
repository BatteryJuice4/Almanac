#!/usr/bin/env python3
"""mkmodid.py — make the 256-byte ID EEPROM image of an expansion module.

Layout: docs/expansion.md (layout version 1). Example, the Meshtastic radio:

    tools/mkmodid.py --vendor 1 --product 1 --rev 1 --ma 120 --baud 115200 \\
        --flags uart,int,open --app mesh --name "Meshtastic Radio" -o mesh.bin

Program the file into the module's 24AA02 (I2C address 0x50) from offset 0.
"""
import argparse
import struct
import sys
import zlib

FLAGS = {"uart": 0x01, "spi": 0x02, "int": 0x04, "open": 0x08, "apppower": 0x10}


def build(vendor, product, rev, ma, baud, flags, app, name):
    for label, text, size in (("app", app, 16), ("name", name, 32)):
        if len(text.encode()) > size:
            sys.exit(f"--{label} is longer than {size} bytes")
    img = bytearray(256)
    img[0:4] = b"PDAX"
    img[4] = 1
    img[5] = flags
    struct.pack_into("<HHBBHI", img, 6, vendor, product, rev, 0, ma, baud)
    img[18:18 + len(app.encode())] = app.encode()
    img[34:34 + len(name.encode())] = name.encode()
    struct.pack_into("<I", img, 252, zlib.crc32(bytes(img[:252])))
    return bytes(img)


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--vendor", type=lambda v: int(v, 0), required=True)
    p.add_argument("--product", type=lambda v: int(v, 0), required=True)
    p.add_argument("--rev", type=int, default=1)
    p.add_argument("--ma", type=int, default=100, help="most current from EXP_3V3, mA")
    p.add_argument("--baud", type=int, default=0)
    p.add_argument("--flags", default="", help="comma list of: " + ", ".join(FLAGS))
    p.add_argument("--app", default="")
    p.add_argument("--name", required=True)
    p.add_argument("-o", "--out", required=True)
    a = p.parse_args()
    flags = 0
    for f in filter(None, a.flags.split(",")):
        if f not in FLAGS:
            sys.exit(f"unknown flag {f!r}")
        flags |= FLAGS[f]
    with open(a.out, "wb") as f:
        f.write(build(a.vendor, a.product, a.rev, a.ma, a.baud, flags, a.app, a.name))


if __name__ == "__main__":
    main()
