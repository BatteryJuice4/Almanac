#!/usr/bin/env python3
"""mkmodid.py — make the 256-byte ID EEPROM image of an expansion module.

Layout: docs/expansion.md (layout version 1). Example, the Meshtastic radio:

    tools/mkmodid.py --vendor 1 --product 1 --rev 1 --ma 120 --baud 115200 \\
        --flags uart,int,open --app mesh --name "Meshtastic Radio" -o mesh.bin

The Maker module (docs/maker.md), with its module-specific data: the chips' addresses,
each input's scale (thousandths) and label:

    tools/mkmodid.py --vendor 1 --product 9 --rev 1 --ma 50 --baud 115200 \\
        --flags uart,int,open --app terminal --name "Maker Module" \\
        --maker 0x49,0x20 --maker-input A0:1000 --maker-input A1:1000 \\
        --maker-input A2:1000 --maker-input VIN:11000 -o maker.bin

Program the file into the module's 24AA02 (I2C address 0x50) from offset 0.
"""
import argparse
import struct
import sys
import zlib

FLAGS = {"uart": 0x01, "spi": 0x02, "int": 0x04, "open": 0x08, "apppower": 0x10}


DATA_OFFSET, DATA_SIZE = 66, 186  # the module-specific bytes


def maker_data(addrs, inputs):
    """The Maker module's layout-1 data (docs/maker.md "ID EEPROM")."""
    ads, tca = (int(v, 0) for v in addrs.split(","))
    if len(inputs) > 4:
        sys.exit("--maker-input: four inputs at most")
    d = bytearray(52)
    d[0:4] = bytes([1, ads, tca, 0])
    for i, spec in enumerate(inputs):
        label, _, scale = spec.partition(":")
        if len(label.encode()) > 8:
            sys.exit(f"--maker-input label {label!r} is longer than 8 bytes")
        struct.pack_into("<I", d, 4 + 4 * i, int(scale or 1000))
        d[20 + 8 * i:20 + 8 * i + len(label.encode())] = label.encode()
    return bytes(d)


def build(vendor, product, rev, ma, baud, flags, app, name, data=b""):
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
    if len(data) > DATA_SIZE:
        sys.exit(f"module data is longer than {DATA_SIZE} bytes")
    img[DATA_OFFSET:DATA_OFFSET + len(data)] = data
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
    p.add_argument("--data", default="", help="module-specific bytes, as hex")
    p.add_argument("--maker", help="Maker module: ADS1115,TCA9534 addresses (0x49,0x20)")
    p.add_argument("--maker-input", action="append", default=[],
                   help="Maker module: LABEL:SCALE for the next input (scale in 1/1000)")
    p.add_argument("-o", "--out", required=True)
    a = p.parse_args()
    flags = 0
    for f in filter(None, a.flags.split(",")):
        if f not in FLAGS:
            sys.exit(f"unknown flag {f!r}")
        flags |= FLAGS[f]
    data = bytes.fromhex(a.data)
    if a.maker:
        data = maker_data(a.maker, a.maker_input)
    with open(a.out, "wb") as f:
        f.write(build(a.vendor, a.product, a.rev, a.ma, a.baud, flags, a.app, a.name, data))


if __name__ == "__main__":
    main()
