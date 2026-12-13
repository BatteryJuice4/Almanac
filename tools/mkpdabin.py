#!/usr/bin/env python3
"""mkpdabin.py ELF APP.BIN [pda.h] — turns a native app linked at address 0 with its
relocations kept (sdk/native/pda_app.ld, --emit-relocs) into app.bin (format in
sdk/include/pda_native.h): the image, the zero-fill size, the entry, and the fixups the
loader applies: 32-bit address words, the upper halves in Thumb MOVT instructions and the
values of RISC-V LUI instructions. The processor (Arm or 32-bit RISC-V) is the ELF file's.
PC-relative relocations need nothing. Anything else is an error, as are constructors.
cargo-pda (the Rust SDK) does the same in Rust: keep the two in step."""
import os
import struct
import sys
import zlib

MAGIC, FORMAT, HEADER = 0x4E4D4C41, 1, 40
RELOC_MOVT, F_ALIGN_64K = 0x80000000, 1
RELOC_LUI, F_ALIGN_4K = 0x40000000, 2
EM_ARM, EM_RISCV = 40, 243
SHT_PROGBITS, SHT_SYMTAB, SHT_RELA, SHT_NOBITS, SHT_REL = 1, 2, 4, 8, 9
SHF_ALLOC = 2
SHN_UNDEF, SHN_ABS = 0, 0xFFF1
R_ABS32, R_TARGET1, R_MOVW_ABS_NC, R_MOVT_ABS = 2, 38, 47, 48
# PC-relative (or no-op) relocations: right wherever the image lands.
PC_RELATIVE = {0, 3, 10, 11, 28, 29, 30, 40, 42, 49, 50, 51, 52, 53, 54, 102, 103}

# RISC-V: likewise, and label differences (ADD/SUB/SET), which no load address changes.
RV_32, RV_HI20, RV_LO12_I, RV_LO12_S = 1, 26, 27, 28
RV_PC_RELATIVE = {0, 16, 17, 18, 19, 23, 24, 25, 43, 44, 45, 51, 57} | set(range(33, 41)) | \
    set(range(52, 57)) | {60, 61}


def fail(msg):
    sys.exit(f"mkpdabin: {msg}")


def api_version(pda_h):
    ver = rev = None
    for line in open(pda_h):
        if line.startswith("#define PDA_API_VERSION"):
            ver = int(line.split()[2])
        if line.startswith("#define PDA_API_REVISION"):
            rev = int(line.split()[2])
    return ver, rev


def convert(elf, ver, rev):
    """ELF bytes -> app.bin bytes and a summary line."""
    if elf[:4] != b"\x7fELF" or elf[4] != 1 or elf[5] != 1:
        fail("not a 32-bit little-endian ELF file")
    (e_type, e_machine, _, e_entry, _, e_shoff, _, _, _, _, e_shentsize, e_shnum,
     e_shstrndx) = struct.unpack_from("<HHIIIIIHHHHHH", elf, 16)
    if e_machine not in (EM_ARM, EM_RISCV):
        fail("not an Arm or RISC-V file (built for the PC? use the device toolchain)")
    riscv = e_machine == EM_RISCV
    e_flags = struct.unpack_from("<I", elf, 36)[0]
    if riscv and e_flags & 0xE:
        fail("built with floating-point registers or the E registers in calls: use -mabi=ilp32")
    if e_type != 2:
        fail("not a linked executable (link with sdk/native/pda_app.ld, without -pie)")
    secs = [struct.unpack_from("<IIIIIIIIII", elf, e_shoff + i * e_shentsize) for i in range(e_shnum)]

    def cstr(sec, off):
        o = secs[sec][4] + off
        return elf[o:elf.index(b"\0", o)].decode()

    def name(s):
        return cstr(e_shstrndx, s[0])

    image, image_end, bss_lo, bss_hi = {}, 0, None, 0
    for s in secs:
        n, typ, flags, addr, off, size = name(s), s[1], s[2], s[3], s[4], s[5]
        if not (flags & SHF_ALLOC) or size == 0:
            continue
        if n.startswith((".init_array", ".preinit_array", ".ctors")):
            fail("the app has constructors (C++ static objects?): not supported")
        if typ == SHT_NOBITS:
            bss_lo = addr if bss_lo is None else min(bss_lo, addr)
            bss_hi = max(bss_hi, addr + size)
        elif typ in (SHT_PROGBITS, 14, 15, 16):
            image[addr] = elf[off:off + size]
            image_end = max(image_end, addr + size)
    image_end = (image_end + 3) & ~3
    blob = bytearray(image_end)
    for addr, data in image.items():
        blob[addr:addr + len(data)] = data
    if bss_lo is not None and bss_lo < image_end:
        fail("zero-fill sections overlap the image: link with sdk/native/pda_app.ld")
    bss = bss_hi - image_end if bss_lo is not None else 0

    fixups, flags, found = set(), 0, False
    for s in secs:
        if s[1] == (SHT_REL if riscv else SHT_RELA) and secs[s[7]][2] & SHF_ALLOC:
            fail(f"{name(s)}: an unexpected kind of relocations")
        if s[1] != (SHT_RELA if riscv else SHT_REL):
            continue
        target = secs[s[7]]
        if not (target[2] & SHF_ALLOC) or target[5] == 0:
            continue  # debug information
        found = True
        symtab = secs[s[6]]
        entry = 12 if riscv else 8
        for k in range(s[5] // entry):
            r_off, r_info = struct.unpack_from("<II", elf, s[4] + k * entry)
            typ, sym = r_info & 0xFF, r_info >> 8
            if typ in (RV_PC_RELATIVE if riscv else PC_RELATIVE):
                continue
            st_name, st_value, _, _, _, st_shndx = struct.unpack_from("<IIIBBH", elf, symtab[4] + sym * 16)
            if st_shndx in (SHN_UNDEF, SHN_ABS):
                continue  # an absent weak symbol (0) or a constant: not an address in the image
            if riscv and typ in (RV_LO12_I, RV_LO12_S):
                flags |= F_ALIGN_4K  # stays right at a 4 KB boundary
            elif riscv and typ == RV_HI20:
                if r_off & 1 or r_off + 4 > image_end:
                    fail(f"LUI at 0x{r_off:x} is misplaced")
                if struct.unpack_from("<I", blob, r_off)[0] & 0x7F != 0x37:
                    fail(f"no LUI at 0x{r_off:x}: link with --no-relax")
                fixups.add(r_off | RELOC_LUI)
                flags |= F_ALIGN_4K
            elif typ == RV_32 if riscv else typ in (R_ABS32, R_TARGET1):
                if r_off + 4 > image_end:
                    fail(f"address word at 0x{r_off:x} is outside the image")
                fixups.add(r_off)
            elif not riscv and typ == R_MOVT_ABS:
                if r_off & 1 or r_off + 4 > image_end:
                    fail(f"MOVT at 0x{r_off:x} is misplaced")
                fixups.add(r_off | RELOC_MOVT)
                flags |= F_ALIGN_64K
            elif not riscv and typ == R_MOVW_ABS_NC:
                flags |= F_ALIGN_64K  # its lower half stays right at a 64 KB boundary
            else:
                fail(f"relocation type {typ} against '{cstr(symtab[6], st_name)}' at "
                     f"0x{r_off:x} is not supported")
    if not found:
        fail("no relocations kept: link with --emit-relocs (-Wl,-q)")
    if (e_entry & 1) != (not riscv) or (e_entry & ~1) >= image_end:
        fail("the entry is not code inside the image (pda__entry missing?)")
    rel = b"".join(struct.pack("<I", r) for r in sorted(fixups, key=lambda r: (r & 0x3FFFFFFF, r)))
    crc = zlib.crc32(rel, zlib.crc32(bytes(blob))) & 0xFFFFFFFF
    header = struct.pack("<IHHHHIIIIIII", MAGIC, 2 if riscv else FORMAT, HEADER, ver, rev, image_end,
                         bss, e_entry, len(fixups), crc, flags, 1 if riscv else 0)
    assert len(header) == HEADER
    upper = sum(1 for r in fixups if r & (RELOC_MOVT | RELOC_LUI))
    return header + bytes(blob) + rel, (f"{image_end} bytes of code and data, {bss} zero-filled, "
                                         f"{len(fixups) - upper} address words, {upper} "
                                         f"{'LUI' if riscv else 'MOVT'}")


def main():
    if len(sys.argv) not in (3, 4):
        fail("usage: mkpdabin.py app.elf app.bin [pda.h]")
    pda_h = sys.argv[3] if len(sys.argv) == 4 else os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "sdk", "include", "pda.h")
    ver, rev = api_version(pda_h)
    out, summary = convert(open(sys.argv[1], "rb").read(), ver, rev)
    with open(sys.argv[2], "wb") as f:
        f.write(out)
    print(f"mkpdabin: {sys.argv[2]}: {summary}")


main()
