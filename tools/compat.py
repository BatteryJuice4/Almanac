#!/usr/bin/env python3
"""compat.py — the compatibility check (docs/compatibility.md): every app still loads.

Installs each app package in the simulator, starts it, and fails if it is refused (an "api"
this system lacks, a manifest it can't read), stopped by an error (a crash report in
PDA/logs/), or not open a moment later. It also checks that the native apps' function table
only grew since the last release (sdk/native/pda_api.released): an app built then must find
every function where it was.

  tools/compat.py --sim build-sim/pda-sim                  the SDK's examples
  tools/compat.py --sim PATH --out DIR pkg/a.pda pkg/b.pda  other packages (the Apps repo's CI)
  tools/compat.py --table                                   only the table check
  tools/compat.py --release                                 after a revision is published: the
                                                            table check, then the snapshot updated

Every simulated module is built in (--builtin), so an app that needs one starts. Native
packages need their simulator build (app.so) in the folder.
"""
import argparse
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIST = ROOT / "sdk/native/pda_api.list"
RELEASED = ROOT / "sdk/native/pda_api.released"
PARTS = "gps,camera,audio,mesh,cellular,env,thermal,fingerprint,keyboard"


def names(path):
    return [l.strip() for l in path.read_text().splitlines() if l.strip() and not l.startswith("#")]


def table_check():
    """Every released function keeps its place; returns a list of problems."""
    if not RELEASED.exists():
        return [f"{RELEASED.relative_to(ROOT)} is missing"]
    now, then = names(LIST), names(RELEASED)
    bad = []
    for i, name in enumerate(then):
        if i >= len(now):
            bad.append(f"the table lost {name} (place {i})")
        elif now[i] != name:
            bad.append(f"place {i} was {name}, is now {now[i]}")
    return bad


def packages(given):
    if given:
        return [Path(p).resolve() for p in given]
    out = []
    for p in sorted((ROOT / "sdk/examples").glob("*.pda")):
        man = json.loads((p / "manifest.json").read_text())
        native = man.get("native")
        if (p / "main.lua").exists() if not native else (p / "app.so").exists():
            out.append(p)
        else:
            print(f"compat: {p.name}: no simulator build, left out")
    return out


def script_for(pkgs):
    lines = ["# made by tools/compat.py: every app installs, starts and stays open"]
    for p in pkgs:
        lines.append(f"copydir {p} /sd/PDA/apps/{p.name}")
    lines += ["usb connect", "usb eject", "wait 200"]
    for p in pkgs:
        app = p.name[:-4]
        lines += [f"app {app}", "wait 300", f"running {app}", f"nofile /sd/PDA/logs/{app}.crash.txt",
                  "app launcher", "wait 100"]
    return "\n".join(lines) + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sim", help="the simulator (pda-sim)")
    ap.add_argument("--out", help="a folder for the script, data and log (default: a temporary one)")
    ap.add_argument("--psram", default="16", choices=["8", "16"])
    ap.add_argument("--table", action="store_true", help="only check the function table")
    ap.add_argument("--release", action="store_true", help="check the table, then make it the released one")
    ap.add_argument("packages", nargs="*")
    a = ap.parse_args()

    bad = table_check()
    for b in bad:
        print(f"compat: function table: {b}")
    if a.release and not bad:
        RELEASED.write_text("# The native function table as last published (tools/compat.py --release).\n"
                            "# Every line keeps its place for ever: docs/compatibility.md.\n" +
                            "\n".join(names(LIST)) + "\n")
        print(f"compat: {RELEASED.relative_to(ROOT)} now has {len(names(LIST))} functions")
    if a.table or a.release or bad:
        return 1 if bad else 0
    if not a.sim:
        ap.error("--sim is needed to run the apps")

    pkgs = packages(a.packages)
    out = Path(a.out) if a.out else Path(tempfile.mkdtemp(prefix="compat-"))
    out.mkdir(parents=True, exist_ok=True)
    script = out / "compat.txt"
    script.write_text(script_for(pkgs))
    cmd = [a.sim, "--headless", "--script", str(script), "--panel", "jdi027", "--psram", a.psram,
           "--builtin", PARTS, "--out-dir", str(out), "--data-dir", str(out / "data"), "--clean-data"]
    r = subprocess.run(cmd, capture_output=True, text=True)
    (out / "compat.log").write_text(r.stdout + r.stderr)
    if r.returncode != 0:
        fails = [l.replace(str(script) + ":", "compat: line ") for l in (r.stdout + r.stderr).splitlines()
                 if l.startswith(str(script) + ":")]
        print("\n".join(fails[-10:]) or (r.stdout + r.stderr)[-2000:])
        print(f"compat: FAILED (log: {out / 'compat.log'})")
        return 1
    shutil.rmtree(out / "data", ignore_errors=True)  # the apps' copies: a card's worth of disk
    print(f"compat: {len(pkgs)} apps load")
    return 0


if __name__ == "__main__":
    sys.exit(main())
