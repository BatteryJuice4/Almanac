#!/usr/bin/env python3
"""mkpdabin.py ELF APP.BIN — turns a native app linked with sdk/native/pda_app.ld into
app.bin (format in sdk/include/pda_native.h): the image (code and data at address 0),
the zero-fill size, the entry, and the R_ARM_RELATIVE fixups as offsets. Anything the
loader can't do (other relocation types, undefined symbols, constructors) is an error."""
import struct
import sys
import zlib

MAGIC, FORMAT, HEADER = 0x4E4D4C41, 1, 40
SHT_PROGBITS, SHT_NOBITS, SHT_REL, SHT_RELA, SHT_DYNSYM = 1, 8, 9, 4, 11
SHF_ALLOC = 2
R_ARM_RELATIVE = 23
DYNAMIC_ONLY = {".dynamic", ".dynsym", ".dynstr", ".hash", ".gnu.hash", ".rel.dyn", ".rela.dyn",
                ".interp", ".ARM.attributes"}


def fail(msg):
    sys.exit(f"mkpdabin: {msg}")


def api_version(sdk_h):
    ver = rev = None
    for line in open(sdk_h):
        if line.startswith("#define PDA_API_VERSION"):
            ver = int(line.split()[2])
        if line.startswith("#define PDA_API_REVISION"):
            rev = int(line.split()[2])
    return ver, rev


def main():
    if len(sys.argv) not in (3, 4):
        fail("usage: mkpdabin.py app.elf app.bin [pda.h]")
    elf = open(sys.argv[1], "rb").read()
    import os
    pda_h = sys.argv[3] if len(sys.argv) == 4 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "sdk", "include", "pda.h")
    ver, rev = api_version(pda_h)
    if elf[:4] != b"\x7fELF" or elf[4] != 1 or elf[5] != 1:
        fail("not a 32-bit little-endian ELF file")
    (e_type, e_machine, _, e_entry, _, e_shoff, _, _, _, _, e_shentsize, e_shnum,
     e_shstrndx) = struct.unpack_from("<HHIIIIIHHHHHH", elf, 16)
    if e_machine != 40:
        fail("not an Arm file (built for the PC? use the device toolchain)")
    secs = []
    for i in range(e_shnum):
        secs.append(struct.unpack_from("<IIIIIIIIII", elf, e_shoff + i * e_shentsize))
    shstr = secs[e_shstrndx]

    def name(s):
        off = shstr[4] + s[0]
        return elf[off:elf.index(b"\0", off)].decode()

    image_end, image = 0, {}
    bss_start, bss_end = None, 0
    for s in secs:
        n, (typ, flags, addr, off, size) = name(s), s[1:6]
        if not (flags & SHF_ALLOC) or size == 0 or n in DYNAMIC_ONLY:
            continue
        if n.startswith(".init_array") or n.startswith(".preinit_array"):
            fail("the app has constructors (C++ static objects?): not supported")
        if typ == SHT_NOBITS:
            bss_start = addr if bss_start is None else min(bss_start, addr)
            bss_end = max(bss_end, addr + size)
        elif typ in (SHT_PROGBITS, 14, 15):
            image[addr] = elf[off:off + size]
            image_end = max(image_end, addr + size)
    image_end = (image_end + 3) & ~3
    blob = bytearray(image_end)
    for addr, data in image.items():
        blob[addr:addr + len(data)] = data
    if bss_start is not None and bss_start < image_end:
        fail("zero-fill sections overlap the image: link with sdk/native/pda_app.ld")
    bss = bss_end - image_end if bss_start is not None else 0
    relocs = []
    dynsym = next((s for s in secs if s[1] == SHT_DYNSYM), None)
    for s in secs:
        if s[1] == SHT_RELA:
            fail(f"{name(s)}: RELA relocations not supported")
        if s[1] != SHT_REL or not (s[2] & SHF_ALLOC):
            continue
        for k in range(s[5] // 8):
            r_off, r_info = struct.unpack_from("<II", elf, s[4] + k * 8)
            typ, sym = r_info & 0xff, r_info >> 8
            if typ != R_ARM_RELATIVE or sym != 0:
                symname = "?"
                if dynsym and sym:
                    st_name = struct.unpack_from("<I", elf, dynsym[4] + sym * 16)[0]
                    dynstr = secs[dynsym[7]]
                    o = dynstr[4] + st_name
                    symname = elf[o:elf.index(b"\0", o)].decode()
                fail(f"relocation type {typ} against '{symname}' at 0x{r_off:x}: only "
                     f"position-independent data is supported (undefined symbol?)")
            if r_off + 4 > image_end:
                fail(f"relocation at 0x{r_off:x} is outside the image")
            relocs.append(r_off)
    if not (e_entry & 1) or (e_entry & ~1) >= image_end:
        fail("entry is not Thumb code inside the image (pda__entry missing?)")
    rel_bytes = b"".join(struct.pack("<I", r) for r in sorted(relocs))
    crc = zlib.crc32(rel_bytes, zlib.crc32(bytes(blob))) & 0xffffffff
    header = struct.pack("<IHHHHIIIII8x", MAGIC, FORMAT, HEADER, ver, rev, image_end, bss,
                         e_entry, len(relocs), crc)
    assert len(header) == HEADER
    with open(sys.argv[2], "wb") as f:
        f.write(header + bytes(blob) + rel_bytes)
    print(f"mkpdabin: {sys.argv[2]}: {image_end} bytes of code and data, {bss} zero-filled, "
          f"{len(relocs)} fixups")


main()
