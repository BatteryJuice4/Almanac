#!/usr/bin/env python3
"""JLCPCB assembly BOM from a KiCad schematic, leaving out what is fitted by hand.

    python3 hardware/tools/jlc_bom.py hardware/rev0/rev0.kicad_sch -o out_dir

Writes out_dir/jlc_bom.csv (Comment, Designator, Footprint, LCSC Part #: upload it to JLCPCB) and
out_dir/hand_fit.csv (the parts to buy and solder by hand, with their LCSC number or a note). A part is left
to hand fitting when its "Fit" field is "hand"; parts marked DNP, kept out of the BOM or off the board are
left out of both. --assemble REF ... has JLCPCB fit those parts even though they are marked Fit=hand (the slot
board's socket: `--assemble J1`).
"""
import argparse
import collections
import csv
import os
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("schematic")
    ap.add_argument("-o", "--out", default=".")
    ap.add_argument("--assemble", nargs="*", default=[], metavar="REF", help="fit these by JLCPCB despite Fit=hand")
    a = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        net = os.path.join(tmp, "n.xml")
        subprocess.run(["kicad-cli", "sch", "export", "netlist", "--format", "kicadxml", "-o", net, a.schematic],
                       check=True, capture_output=True)
        root = ET.parse(net).getroot()
    jlc, hand = collections.OrderedDict(), collections.OrderedDict()
    for c in root.iter("comp"):
        ref = c.get("ref")
        fields = {f.get("name"): (f.text or "") for f in c.iter("field")}
        props = {p.get("name"): p.get("value") for p in c.iter("property")}
        if "dnp" in props or "exclude_from_bom" in props or "exclude_from_board" in props:
            continue
        value, fp = c.findtext("value") or "", (c.findtext("footprint") or "").split(":")[-1]
        lcsc = fields.get("LCSC", "")
        if fields.get("Fit", "").lower() == "hand" and ref not in a.assemble:
            key = (fp, lcsc, fields.get("MPN", ""), fields.get("Sourcing", ""))  # one row a part, whatever its name
            hand.setdefault(key, []).append((ref, value))
        elif lcsc:
            jlc.setdefault((value, fp, lcsc), []).append(ref)
        else:
            print(f"warning: {ref} has no LCSC number and is not marked Fit=hand", file=sys.stderr)
    os.makedirs(a.out, exist_ok=True)
    with open(os.path.join(a.out, "jlc_bom.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Comment", "Designator", "Footprint", "LCSC Part #"])
        for (value, fp, lcsc), refs in jlc.items():
            w.writerow([value, ",".join(refs), fp, lcsc])
    with open(os.path.join(a.out, "hand_fit.csv"), "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["Value", "Designator", "Quantity", "Footprint", "LCSC Part #", "MPN", "Note"])
        for (fp, lcsc, mpn, note), parts in hand.items():
            values = list(dict.fromkeys(v for _, v in parts))
            w.writerow([" / ".join(values), ",".join(r for r, _ in parts), len(parts), fp, lcsc, mpn, note])
    print(f"JLCPCB: {sum(len(r) for r in jlc.values())} parts in {len(jlc)} kinds; "
          f"by hand: {sum(len(p) for p in hand.values())} parts in {len(hand)} kinds")


if __name__ == "__main__":
    main()
