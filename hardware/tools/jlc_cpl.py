#!/usr/bin/env python3
"""JLCPCB pick-and-place (CPL) file for the parts in a jlc_bom.csv.

    python3 hardware/tools/jlc_cpl.py hardware/rev0/rev0.kicad_pcb out_dir/jlc_bom.csv -o out_dir

Writes out_dir/jlc_cpl.csv (Designator, Mid X, Mid Y, Layer, Rotation; mm, KiCad's own coordinates, the same as
the Gerbers') and out_dir/orientation_check.csv (the parts whose turn matters, to look at in JLCPCB's placement
preview). Only parts in the BOM are written: hand-fitted, not-fitted and board-only parts (fiducials) are left
out, since JLCPCB refuses a CPL row with no BOM line. Rotation is KiCad's, with no correction: JLCPCB's
preview shows each part on its pads, and its engineers check pin 1 before assembly; put a correction found there
in ROT_FIX so the next export has it.
"""
import argparse
import csv
import os
import re
import subprocess
import sys
import tempfile

# footprint name (regular expression) -> degrees added to KiCad's rotation, for JLCPCB; none known yet
ROT_FIX = {}

# parts whose turn matters: anything but two-pad resistors, capacitors, inductors and ferrites
UNPOLAR = re.compile(r"^(R|C|L|FB)\d")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("board")
    ap.add_argument("bom", help="jlc_bom.csv from jlc_bom.py")
    ap.add_argument("-o", "--out", default=".")
    a = ap.parse_args()
    want = {}
    with open(a.bom, newline="") as f:
        for row in csv.DictReader(f):
            for ref in row["Designator"].split(","):
                want[ref] = row
    with tempfile.TemporaryDirectory() as tmp:
        pos = os.path.join(tmp, "pos.csv")
        subprocess.run(["kicad-cli", "pcb", "export", "pos", "--format", "csv", "--units", "mm", "--side", "both",
                        "-o", pos, a.board], check=True, capture_output=True)
        with open(pos, newline="") as f:
            rows = {r["Ref"]: r for r in csv.DictReader(f)}
    missing = sorted(set(want) - set(rows))
    if missing:
        sys.exit(f"error: in the BOM but not on the board: {', '.join(missing)}")
    os.makedirs(a.out, exist_ok=True)
    key = lambda r: (re.sub(r"\d+$", "", r), int(re.search(r"\d+$", r).group()))
    sides, check = {}, []
    with open(os.path.join(a.out, "jlc_cpl.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Designator", "Mid X", "Mid Y", "Layer", "Rotation"])
        for ref in sorted(want, key=key):
            r = rows[ref]
            rot = float(r["Rot"])
            for pat, add in ROT_FIX.items():
                if re.search(pat, r["Package"]):
                    rot += add
            rot %= 360
            layer = "Top" if r["Side"] == "top" else "Bottom"
            sides[layer] = sides.get(layer, 0) + 1
            w.writerow([ref, f"{float(r['PosX']):.4f}", f"{float(r['PosY']):.4f}", layer, f"{rot:g}"])
            if not UNPOLAR.match(ref):
                check.append([ref, want[ref]["Comment"], r["Package"], f"{rot:g}"])
    with open(os.path.join(a.out, "orientation_check.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Designator", "Comment", "Footprint", "Rotation"])
        w.writerows(check)
    print(f"CPL: {len(want)} parts ({', '.join(f'{n} {s.lower()}' for s, n in sides.items())}); "
          f"{len(check)} to check for orientation; left out: {len(rows) - len(want)} hand-fitted, "
          f"not fitted or board-only")
    if "Bottom" in sides:
        print("warning: parts on the bottom need JLCPCB's Standard assembly, not Economic", file=sys.stderr)


if __name__ == "__main__":
    main()
