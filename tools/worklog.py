#!/usr/bin/env python3
"""What the screen tests' work costs on the device: runs scripts with pda-sim --work-log and
sums the logs up, worst first. Two runs can be compared, so a change shows what it brought.

  tools/worklog.py run  --sim build-prof/pda-sim --out before.tsv [tests/ui/*.txt]
  tools/worklog.py top  before.tsv [-n 40]
  tools/worklog.py diff before.tsv after.tsv [-n 20]

Build the simulator optimized first, or the figures are those of slow code:
  cmake -S sim -B build-prof -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
Instructions (Linux only) are the same each run; milliseconds are the device's, estimated
(docs/speed.md).
"""
import argparse
import glob
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def run(args):
    scripts = args.scripts or sorted(glob.glob(os.path.join(ROOT, "tests/ui/*.txt")))
    sim = os.path.abspath(args.sim)
    with tempfile.TemporaryDirectory() as tmp, open(args.out, "w") as out:
        for s in scripts:
            s = os.path.abspath(s)
            head = "".join(open(s).readlines()[:3])
            m = re.search(r"^# panel: ([a-z0-9]+)", head, re.M)
            d = re.search(r"^# device: ([a-z0-9]+)", head, re.M)  # the phone (docs/phone.md)
            where = ["--device", d.group(1)] if d else ["--panel", m.group(1) if m else "jdi027"]
            log = os.path.join(tmp, "log")
            r = subprocess.run([sim, "--headless", "--script", s, *where,
                                "--work-log", log, "--out-dir", tmp, "--data-dir", os.path.join(tmp, "data"),
                                "--clean-data"], cwd=tmp, capture_output=True, text=True)
            if r.returncode:
                print(f"{os.path.basename(s)}: the script failed", file=sys.stderr)
            lines = open(s).read().split("\n")
            for row in open(log):
                n, rest = row.rstrip("\n").split("\t", 1)
                what = lines[int(n) - 1].split("#")[0].strip() if int(n) else "(start)"
                out.write(f"{os.path.basename(s)}:{n}\t{what[:50]}\t{rest}\n")


def load(path):
    """(where, what, app, cpu ms, kinstr, lcd ms, storage ms, flushes) per piece of work,
    pieces of the same script line added up."""
    rows = {}
    for line in open(path):
        w, what, app, *n = line.rstrip("\n").split("\t")
        n = [float(v) for v in n]
        if w in rows:
            rows[w][1:] = [app] + [a + b for a, b in zip(rows[w][2:], n)]
        else:
            rows[w] = [what, app] + n
    return rows


def show(rows):
    print(f"{'cpu ms':>8} {'k instr':>9} {'lcd ms':>7} {'card ms':>7}  where")
    for w, (what, app, cpu, ki, lcd, st, _) in rows:
        print(f"{cpu:8.1f} {ki:9.0f} {lcd:7.1f} {st:7.1f}  {w:<28} {app:<12} {what}")


def totals(rows, name):
    t = [sum(r[i] for r in rows.values()) for i in range(2, 6)]
    print(f"{name}: {len(rows)} steps, cpu {t[0] / 1000:.1f} s, {t[1] / 1000:.0f} M instructions, "
          f"display {t[2] / 1000:.1f} s, storage {t[3] / 1000:.1f} s")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("run")
    p.add_argument("--sim", default=os.path.join(ROOT, "build-prof/pda-sim"))
    p.add_argument("--out", required=True)
    p.add_argument("scripts", nargs="*")
    p = sub.add_parser("top")
    p.add_argument("log")
    p.add_argument("-n", type=int, default=40)
    p = sub.add_parser("diff")
    p.add_argument("before")
    p.add_argument("after")
    p.add_argument("-n", type=int, default=20)
    args = ap.parse_args()
    if args.cmd == "run":
        run(args)
        totals(load(args.out), args.out)
        return
    if args.cmd == "top":
        rows = load(args.log)
        totals(rows, args.log)
        key = 3 if any(r[3] for r in rows.values()) else 2
        show(sorted(rows.items(), key=lambda r: -r[1][key])[:args.n])
        return
    a, b = load(args.before), load(args.after)
    totals(a, args.before)
    totals(b, args.after)
    both = sorted((w for w in a if w in b), key=lambda w: -abs(a[w][3] - b[w][3]))[:args.n]
    print(f"{'k instr':>9} -> {'':>7}  {'cpu ms':>7} -> {'':>5}  where")
    for w in both:
        print(f"{a[w][3]:9.0f} -> {b[w][3]:7.0f}  {a[w][2]:7.1f} -> {b[w][2]:5.1f}  {w:<28} {a[w][0]}")


main()
