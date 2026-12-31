#!/usr/bin/env python3
"""Wake budgets (2026-12-31): how often the device wakes in a scripted day, against a budget.

Battery life in weeks depends on the device staying asleep. Each script in tests/power/ sets a
scene (Mail checking every 30 minutes, Wi-Fi gone, the device left alone) and lets simulated time
run; this runs it in the simulator with --power-log and counts:

  starts  turning on from off (an alarm, a background job: Mail, weather, the backup)
  wakes   idle waits that ended while on (a timer, an event: the clock's minute, a tick)

against the budget in the script's first lines:

  # budget: starts 55 wakes 120

and fails above it, printing what woke it, so a change that wakes the device more often than it
should (a job retrying every few seconds, a timer left running) is caught before the board can
measure the current. Usage:

  tools/wakebudget.py --sim build-sim/pda-sim tests/power/mail_30.txt [more scripts]
"""
import argparse
import collections
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def budget(script):
    with open(script) as h:
        for line in h.readlines()[:8]:
            m = re.match(r"#\s*budget:\s*starts\s+(\d+)\s+wakes\s+(\d+)", line)
            if m:
                return int(m.group(1)), int(m.group(2))
    sys.exit(f"{script}: no '# budget: starts N wakes N' line")


def run(sim, script):
    with tempfile.TemporaryDirectory(prefix="wakebudget-") as d:
        log = os.path.join(d, "power.log")
        r = subprocess.run([sim, "--headless", "--panel", "jdi027", "--data-dir", os.path.join(d, "data"),
                            "--clean-data", "--script", script, "--power-log", log],
                           stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True, timeout=1200)
        if r.returncode != 0:
            sys.stderr.write(r.stderr[-3000:])
            return None
        with open(log) as h:
            return [line.split(None, 2) for line in h if line.strip()]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sim", default=os.path.join(ROOT, "build-sim", "pda-sim"))
    ap.add_argument("scripts", nargs="+")
    a = ap.parse_args()
    bad = 0
    for script in a.scripts:
        max_starts, max_wakes = budget(script)
        rows = run(a.sim, script)
        if rows is None:
            print(f"{os.path.basename(script)}: the script failed")
            bad += 1
            continue
        starts, wakes = collections.Counter(), collections.Counter()
        end_ms = 0
        for row in rows:
            ms, what = int(row[0]), row[1]
            why = row[2].strip() if len(row) > 2 else ""
            end_ms = max(end_ms, ms)
            if what == "on" and why != "quit":
                starts[why or "?"] += 1
            elif what == "wake":
                wakes[why or "?"] += 1
        ns, nw = sum(starts.values()), sum(wakes.values())
        hours = end_ms / 3600000 or 1
        ok = ns <= max_starts and nw <= max_wakes
        bad += not ok
        print(f"{os.path.basename(script)}: {'ok' if ok else 'OVER BUDGET'} in {hours:.1f} simulated hours: "
              f"{ns} starts (budget {max_starts}), {nw} wakes (budget {max_wakes})")
        for name, c in (("starts", starts), ("wakes", wakes)):
            if c:
                print(f"  {name}: " + ", ".join(f"{why} {n}" for why, n in c.most_common()))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
