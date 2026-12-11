#!/usr/bin/env python3
"""tools/mkpda.py FOLDER.pda [OUT.pda]: a one-file app package (docs/store.md) from a
package folder: its files at the zip's root, deflated, hidden files (".git", ".DS_Store")
left out, checked against the device's rules (os/pkgzip.h): names, at most 4 folders
deep, 256 files, 4 MB unpacked, manifest.json present. OUT defaults to
build/pkg/<id>.<version>.pda.
"""
import json
import os
import sys
import zipfile

MAX_BYTES = 4 * 1024 * 1024
MAX_FILES = 256
MAX_DEPTH = 4


def fail(msg):
    sys.exit(f"mkpda: {msg}")


def main():
    if len(sys.argv) not in (2, 3):
        fail(__doc__.strip().splitlines()[0])
    src = sys.argv[1].rstrip("/")
    if not os.path.isfile(os.path.join(src, "manifest.json")):
        fail(f"{src}: no manifest.json")
    files = []
    for root, dirs, names in os.walk(src):
        dirs[:] = sorted(d for d in dirs if not d.startswith("."))
        for n in sorted(names):
            if n.startswith("."):
                continue
            rel = os.path.relpath(os.path.join(root, n), src).replace(os.sep, "/")
            if rel.count("/") > MAX_DEPTH or any(c in rel for c in "\\:") or \
                    any(ord(c) < 32 or ord(c) == 127 for c in rel):
                fail(f"{rel}: a name the device refuses")
            files.append(rel)
    total = sum(os.path.getsize(os.path.join(src, f)) for f in files)
    if len(files) > MAX_FILES or total > MAX_BYTES:
        fail(f"{len(files)} files, {total} bytes: over the limits ({MAX_FILES}, {MAX_BYTES})")
    ident = os.path.basename(src)
    if ident.endswith(".pda"):
        ident = ident[:-4]
    with open(os.path.join(src, "manifest.json"), encoding="utf-8") as f:
        version = str(json.load(f).get("version", "0"))
    out = sys.argv[2] if len(sys.argv) == 3 else os.path.join("build", "pkg", f"{ident}.{version}.pda")
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for f in files:
            z.write(os.path.join(src, f), f)
    print(f"{out}: {len(files)} files, {total} bytes unpacked, {os.path.getsize(out)} packed")


main()
