#!/usr/bin/env python3
"""bringup.py — the bring-up kit's PC half (docs/bringup.md).

Runs the board's `bringup` console command over USB serial, reads the current in each power
state (from a Power Profiler Kit II, or typed in from its window), and writes:
  docs/bringup/<date>-<device>.md   the whole report: parts, port check, tests, power states
  docs/power-log.md                 one row per measured state, newest first (CLAUDE.md §3)

  tools/bringup.py                              # /dev/ttyACM0, asks for each reading
  tools/bringup.py --ppk2 auto --sleep          # the PPK2 measures; ends with Pstate sleep
  tools/bringup.py --what parts                 # only the parts (nothing to measure)
  tools/bringup.py --replay out.txt --readings awake=21.4,sleep=0.21 --dry-run
  tools/bringup.py --card-log log.txt --ppk2-csv recording.csv   # a run from the card, no USB

Without USB (docs/bringup.md): put one line in the card's PDA/bringup/run.txt ("power 20 sleep"),
record with the PPK2's own app from before the board gets power, and afterwards give this tool
the card's PDA/bringup/log.txt and the recording exported as CSV. The board's start is found as
the first sample above --start-ua (or give --offset-ms: where the board's 0 ms is in the CSV).

Serial: pyserial if it is installed, else the tty directly (Linux, macOS). The PPK2 needs
`pip install ppk2-api` (IRNAS); untested here: no PPK2 on this machine yet.
Only the Python standard library otherwise.
"""
import argparse
import datetime
import os
import re
import select
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


# ---- The lines ------------------------------------------------------------------------------

class Report:
    def __init__(self):
        self.device = self.chip = "?"
        self.big_mb = 0
        self.parts = []    # (name, state, note)
        self.checks = []   # (what, verdict, detail)
        self.tests = []
        self.states = []   # dicts: id, seconds, what, mean_ma, max_ma, how
        self.done = None   # (ok, absent, failed)
        self.sleep_back = None  # text about the board coming back after Pstate
        self.other = []    # everything else the board said

    def state(self, sid):
        for s in self.states:
            if s["id"] == sid:
                return s
        return None

    def feed(self, line):
        """One line from the board; returns ('state', id) / ('end', id) / ('done',) / None."""
        line = line.rstrip("\r\n")
        if not line.startswith("@"):
            if line.strip():
                self.other.append(line)
            return None
        tag, _, rest = line.partition(" ")
        f = rest.split("|")
        if tag == "@bringup" and len(f) >= 4:
            self.device, self.chip, self.big_mb = f[1], f[2], int(f[3] or 0)
        elif tag == "@part" and len(f) >= 3:
            self.parts.append((f[0], f[1], "|".join(f[2:])))
        elif tag == "@check" and len(f) >= 3:
            self.checks.append((f[0], f[1], "|".join(f[2:])))
        elif tag == "@test" and len(f) >= 3:
            self.tests.append((f[0], f[1], "|".join(f[2:])))
        elif tag == "@state" and len(f) >= 3:
            self.states.append({"id": f[0], "seconds": int(f[1] or 0), "what": "|".join(f[2:]),
                                "mean_ma": None, "max_ma": None, "how": ""})
            return ("state", f[0])
        elif tag == "@state-end":
            return ("end", rest.strip())
        elif tag == "@done" and len(f) >= 3:
            self.done = tuple(int(x or 0) for x in f[:3])
            return ("done",)
        return None


# ---- Serial ---------------------------------------------------------------------------------

class Tty:
    """A serial port: pyserial when there, else the tty in raw mode."""

    def __init__(self, path):
        self.path = path
        self.buf = b""
        try:
            import serial  # noqa: F401
            self.ser = serial.Serial(path, 115200, timeout=0)
            self.fd = self.ser.fileno()
        except ImportError:
            import termios
            import tty
            self.ser = None
            self.fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
            tty.setraw(self.fd)
            attrs = termios.tcgetattr(self.fd)
            attrs[3] &= ~termios.ECHO
            termios.tcsetattr(self.fd, termios.TCSANOW, attrs)

    def write(self, text):
        data = text.encode()
        if self.ser:
            self.ser.write(data)
        else:
            os.write(self.fd, data)

    def readline(self, timeout):
        """A line, or None after `timeout` seconds; raises OSError when the port went away."""
        end = time.time() + timeout
        while b"\n" not in self.buf:
            left = end - time.time()
            if left <= 0:
                return None
            r, _, _ = select.select([self.fd], [], [], left)
            if r:
                chunk = os.read(self.fd, 4096)
                if not chunk:
                    raise OSError("the port closed")
                self.buf += chunk
        line, _, self.buf = self.buf.partition(b"\n")
        return line.decode("utf-8", "replace").replace("\r", "")

    def close(self):
        try:
            if self.ser:
                self.ser.close()
            else:
                os.close(self.fd)
        except OSError:
            pass


# ---- The PPK2 -------------------------------------------------------------------------------

class Ppk2:
    """Samples all the time in a thread; each state's samples go under its id. Untested."""

    def __init__(self, port, mode, volts):
        from ppk2_api.ppk2_api import PPK2_API
        if port == "auto":
            found = PPK2_API.list_devices()
            if not found:
                sys.exit("bringup: no PPK2 found")
            port = found[0] if isinstance(found[0], str) else found[0][0]
        self.ppk = PPK2_API(port, timeout=1, write_timeout=1, exclusive=True)
        self.ppk.get_modifiers()
        if mode == "source":
            self.ppk.use_source_meter()
            self.ppk.set_source_voltage(int(volts * 1000))
            self.ppk.toggle_DUT_power("ON")
        else:
            self.ppk.use_ampere_meter()
        self.label = None
        self.samples = {}
        self.lock = threading.Lock()
        self.running = True
        self.ppk.start_measuring()
        self.thread = threading.Thread(target=self.run, daemon=True)
        self.thread.start()

    def run(self):
        while self.running:
            data = self.ppk.get_data()
            if data:
                ua, _ = self.ppk.get_samples(data)
                with self.lock:
                    if self.label:
                        self.samples.setdefault(self.label, []).extend(ua)
            time.sleep(0.01)

    def begin(self, sid):
        with self.lock:
            self.label = sid
            self.samples[sid] = []

    def end(self):
        with self.lock:
            sid, self.label = self.label, None
            got = self.samples.get(sid, [])
        # the first second is the change itself: left out (100 000 samples a second)
        got = got[100000:] if len(got) > 200000 else got
        if not got:
            return None, None
        return sum(got) / len(got) / 1000.0, max(got) / 1000.0

    def close(self):
        self.running = False
        self.thread.join(timeout=2)
        try:
            self.ppk.stop_measuring()
        except Exception:
            pass


# ---- A recording exported from the PPK2's app (a card run) ----------------------------------

def read_ppk2_csv(path):
    """(ms, uA) pairs from the Power Profiler app's CSV export: the first two columns,
    "Timestamp(ms),Current(uA)"; a header line is skipped."""
    import csv
    out = []
    with open(path, newline="", encoding="utf-8", errors="replace") as f:
        for row in csv.reader(f):
            if len(row) < 2:
                continue
            try:
                out.append((float(row[0]), float(row[1])))
            except ValueError:
                continue  # the header
    return out


def board_start_ms(samples, start_ua):
    """Where the board got power: the first sample above start_ua."""
    for t, ua in samples:
        if ua > start_ua:
            return t
    return None


def measure_window(samples, t0, t1):
    """Mean and peak in mA over [t0, t1), leaving out the first second (the change itself)."""
    if t1 - t0 > 2000:
        t0 += 1000
    got = [ua for t, ua in samples if t0 <= t < t1]
    if not got:
        return None, None
    return sum(got) / len(got) / 1000.0, max(got) / 1000.0


def read_card_log(path, rep):
    """A card run's log: each line after its time in ms since the board's start. Returns the
    transcript (without times) and each state's (start, end) in the board's ms."""
    transcript, spans, open_id, woke = [], {}, None, False
    with open(path, encoding="utf-8", errors="replace") as f:
        for raw in f:
            raw = raw.rstrip("\r\n")
            stamp, _, line = raw.partition(" ")
            if not stamp.isdigit():
                stamp, line = None, raw
            t = int(stamp) if stamp else None
            transcript.append(line)
            if line.startswith("@card") or line.startswith("@woke"):
                woke = woke or line.startswith("@woke")
                continue
            ev = rep.feed(line)
            if ev and ev[0] == "state" and t is not None:
                spans[ev[1]] = [t, None]
                open_id = ev[1]
            elif ev and ev[0] == "end" and ev[1] in spans and t is not None:
                spans[ev[1]][1] = t
                open_id = None
    if open_id:  # ended in Pstate: the state lasted its seconds
        s = rep.state(open_id)
        spans[open_id][1] = spans[open_id][0] + 300 + max(s["seconds"], 1) * 1000
        m = [l for l in transcript if l.startswith("last Pstate:")]
        rep.sleep_back = ("came back; " + m[0][len("last Pstate: "):]) if m else \
            ("the next start said it was not a Pstate wake" if woke else
             "no word yet: start the board once more with the card in, then read the log again")
    return transcript, spans


# ---- Readings typed in ----------------------------------------------------------------------

def ask_reading(state, given, interactive):
    if state["id"] in given:
        return given[state["id"]], None, "typed in"
    if not interactive:
        return None, None, ""
    while True:
        try:
            text = input(f"  mean current in '{state['id']}' (mA; blank: not measured): ").strip()
        except EOFError:
            return None, None, ""
        if not text:
            return None, None, ""
        try:
            return float(text.replace(",", ".")), None, "PPK2 window, typed in"
        except ValueError:
            print("  a number, like 21.4 or 0.215")


# ---- Writing --------------------------------------------------------------------------------

def git_commit():
    try:
        return subprocess.run(["git", "-C", ROOT, "rev-parse", "--short", "HEAD"], capture_output=True,
                              text=True, check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return "?"


def fmt_ma(v):
    if v is None:
        return "*not measured*"
    return f"{v:.3f} mA" if v < 10 else f"{v:.1f} mA"


def esc(text):
    return text.replace("|", "\\|")


def report_md(rep, args, date, commit):
    out = [f"# Bring-up: {rep.device} ({date})", "",
           f"Board: {args.board or rep.device}; chip {rep.chip}; big memory {rep.big_mb} MB; firmware "
           f"at {commit}; supply: {args.supply or 'not given'}. Written by `tools/bringup.py` "
           "(docs/bringup.md).", ""]
    rows = rep.checks + rep.tests
    counted = (sum(r[1] == "ok" for r in rows), sum(r[1] == "-" for r in rows),
               sum(r[1] not in ("ok", "-") for r in rows))
    if rep.done:
        out += [f"**{rep.done[0]} ok, {rep.done[1]} not here, {rep.done[2]} failed.**", ""]
    elif rep.state("sleep"):
        out += [f"**{counted[0]} ok, {counted[1]} not here, {counted[2]} failed**; the run ended in Pstate "
                "sleep (the board restarts, so it prints no totals itself).", ""]
    else:
        out += ["**The run did not finish** (no `@done` line): the board stopped answering.", ""]
    if rep.parts:
        out += ["## Parts", "", "| Part | State | Note |", "|---|---|---|"]
        out += [f"| {esc(a)} | {esc(b)} | {esc(c)} |" for a, b, c in rep.parts] + [""]
    for title, rows in (("Port check", rep.checks), ("Tests", rep.tests)):
        if rows:
            out += [f"## {title}", "", "| What | Result | Detail |", "|---|---|---|"]
            out += [f"| {esc(a)} | {'ok' if b == 'ok' else ('not here' if b == '-' else '**' + b + '**')} "
                    f"| {esc(c)} |" for a, b, c in rows] + [""]
    if rep.states:
        out += ["## Power states", "", "| State | Held | What | Mean | Max | How |", "|---|---|---|---|---|---|"]
        for s in rep.states:
            out.append(f"| {s['id']} | {s['seconds']} s | {esc(s['what'])} | {fmt_ma(s['mean_ma'])} | "
                       f"{fmt_ma(s['max_ma']) if s['max_ma'] is not None else ''} | {s['how']} |")
        out.append("")
    if rep.sleep_back:
        out += ["After the Pstate sleep: " + rep.sleep_back, ""]
    fails = [f"- {a}: {c}" for a, b, c in rep.checks + rep.tests if b not in ("ok", "-")]
    fails += [f"- {a}: did not answer ({c}); fine if it is not fitted yet" for a, b, c in rep.parts
              if b == "MISSING"]
    if fails:
        out += ["## To look at", ""] + fails + [""]
    return "\n".join(out)


def log_rows(rep, args, date, commit):
    rows = []
    for s in rep.states:
        if s["mean_ma"] is None:
            continue
        cur = fmt_ma(s["mean_ma"]) + (f" (max {fmt_ma(s['max_ma'])})" if s["max_ma"] is not None else "")
        note = f"bring-up kit, held {s['seconds']} s, {s['how']}"
        if s["id"] == "sleep" and rep.sleep_back:
            note += "; " + rep.sleep_back
        rows.append(f"| {date} | {commit} | {esc(args.board or rep.device)} | {esc(args.supply or '')} | "
                    f"{esc(s['what'])} | {cur} | {esc(note)} |")
    return rows


def add_to_log(path, rows):
    with open(path, encoding="utf-8") as f:
        lines = f.read().split("\n")
    # newest first: right under the table's |---| line
    for i, l in enumerate(lines):
        if l.startswith("|---"):
            lines[i + 1:i + 1] = rows
            break
    else:
        sys.exit(f"bringup: no table in {path}")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


def report_path(folder, date, device):
    base = re.sub(r"[^A-Za-z0-9._-]+", "-", device).strip("-") or "device"
    path = os.path.join(folder, f"{date}-{base}.md")
    n = 2
    while os.path.exists(path):
        path = os.path.join(folder, f"{date}-{base}-{n}.md")
        n += 1
    return path


# ---- Running --------------------------------------------------------------------------------

def wait_back(path, seconds):
    """After Pstate: the port goes away and comes back when the board has restarted (or, if
    it never went away, is tried again after 3 s)."""
    start = time.time()
    gone = False
    while time.time() < start + seconds:
        if not os.path.exists(path):
            gone = True
        elif gone or time.time() > start + 3:
            try:
                return Tty(path)
            except OSError:
                pass
        time.sleep(0.5)
    return None


def run_live(args, rep, given, interactive):
    tty = Tty(args.port)
    meter = Ppk2(args.ppk2, args.ppk2_mode, args.ppk2_volts) if args.ppk2 else None
    transcript = []
    cmd = f"bringup {args.what} {args.seconds}" + (" sleep" if args.sleep else "")
    tty.write("\r\n")
    while tty.readline(0.5) is not None:  # what was waiting
        pass
    tty.write(cmd + "\r\n")
    current = None
    slept = False
    try:
        while True:
            wait = rep.state("sleep")["seconds"] + 5 if current == "sleep" else 60
            try:
                line = tty.readline(wait)
            except OSError:
                line = None
                if current == "sleep":
                    slept = True
                    break
                raise
            if line is None:
                if current == "sleep":
                    slept = True
                    break
                sys.exit("bringup: the board stopped answering")
            if line.startswith(">") or line.strip() == cmd:
                continue
            transcript.append(line)
            print(line)
            ev = rep.feed(line)
            if not ev:
                continue
            if ev[0] == "state":
                current = ev[1]
                s = rep.state(current)
                print(f"\n  >>> NOW: {s['what']} for {s['seconds']} s\n")
                if meter:
                    meter.begin(current)
            elif ev[0] == "end":
                finish_state(rep.state(ev[1]), meter, given, interactive)
                current = None
            elif ev[0] == "done":
                break
    finally:
        tty.close()
    if slept:
        s = rep.state("sleep")
        if meter:
            time.sleep(max(0, s["seconds"] - 1))
        finish_state(s, meter, given, interactive)
        print("  waiting for the board to come back ...")
        tty = wait_back(args.port, s["seconds"] + 60)
        if not tty:
            rep.sleep_back = "the board did not come back within a minute"
        else:
            time.sleep(1.5)
            tty.write("status\r\n")
            got = []
            while True:
                line = tty.readline(3)
                if line is None:
                    break
                got.append(line)
                transcript.append(line)
            tty.close()
            m = [l for l in got if l.startswith("last Pstate:")]
            rep.sleep_back = ("came back; " + m[0][len("last Pstate: "):]) if m else \
                "came back, but `status` said nothing of the sleep"
        print("  " + rep.sleep_back)
    if meter:
        meter.close()
    return transcript


def finish_state(s, meter, given, interactive):
    if s is None:
        return
    if meter:
        s["mean_ma"], s["max_ma"] = meter.end()
        s["how"] = "PPK2"
        print(f"  {s['id']}: {fmt_ma(s['mean_ma'])}")
    else:
        s["mean_ma"], s["max_ma"], s["how"] = ask_reading(s, given, interactive)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--port", default="/dev/ttyACM0", help="the board's USB serial port")
    ap.add_argument("--what", choices=["all", "parts", "power"], default="all")
    ap.add_argument("--seconds", type=int, default=10, help="seconds in each power state")
    ap.add_argument("--sleep", action="store_true", help="end with Pstate sleep (the board restarts)")
    ap.add_argument("--ppk2", metavar="PORT", help="measure with a PPK2 ('auto': the first one)")
    ap.add_argument("--ppk2-mode", choices=["ampere", "source"], default="ampere")
    ap.add_argument("--ppk2-volts", type=float, default=3.7, help="source mode's voltage")
    ap.add_argument("--readings", default="", help="state=mA,... instead of asking")
    ap.add_argument("--board", default="", help="for the log, like 'bare Pico Plus 2 W' (default: the device)")
    ap.add_argument("--supply", default="", help="for the log, like 'PPK2 source 3.7 V on VSYS'")
    ap.add_argument("--replay", metavar="FILE", help="read a saved run instead of a board")
    ap.add_argument("--card-log", metavar="FILE", help="a run from the card: its PDA/bringup/log.txt")
    ap.add_argument("--ppk2-csv", metavar="FILE", help="with --card-log: the PPK2 app's recording as CSV")
    ap.add_argument("--offset-ms", type=float, help="where the board's start is in the CSV (default: found)")
    ap.add_argument("--start-ua", type=float, default=1000.0,
                    help="the board's start: the first sample above this (µA)")
    ap.add_argument("--log", default=os.path.join(ROOT, "docs", "power-log.md"))
    ap.add_argument("--report-dir", default=os.path.join(ROOT, "docs", "bringup"))
    ap.add_argument("--date", default=datetime.date.today().isoformat())
    ap.add_argument("--commit", default=None)
    ap.add_argument("--dry-run", action="store_true", help="print, write nothing")
    args = ap.parse_args()

    given = {}
    for item in filter(None, args.readings.split(",")):
        k, _, v = item.partition("=")
        given[k.strip()] = float(v)
    interactive = sys.stdin.isatty() and not args.ppk2
    rep = Report()
    if args.card_log:
        transcript, spans = read_card_log(args.card_log, rep)
        samples = read_ppk2_csv(args.ppk2_csv) if args.ppk2_csv else []
        zero = args.offset_ms if args.offset_ms is not None else board_start_ms(samples, args.start_ua)
        if samples and zero is None:
            sys.exit(f"bringup: no sample above {args.start_ua:g} µA in {args.ppk2_csv}: give --offset-ms")
        if samples:
            print(f"bringup: the board's start at {zero:.1f} ms in the recording")
        for s in rep.states:
            span = spans.get(s["id"])
            if samples and span and span[1] is not None:
                s["mean_ma"], s["max_ma"] = measure_window(samples, zero + span[0], zero + span[1])
                s["how"] = "PPK2 recording" if s["mean_ma"] is not None else ""
                if s["mean_ma"] is None:
                    print(f"bringup: '{s['id']}' is outside the recording")
            else:
                finish_state(s, None, given, interactive)
    elif args.replay:
        with open(args.replay, encoding="utf-8", errors="replace") as f:
            transcript = f.read().split("\n")
        current = None
        for line in transcript:
            ev = rep.feed(line)
            if ev and ev[0] == "state":
                current = ev[1]
            elif ev and ev[0] == "end":
                finish_state(rep.state(ev[1]), None, given, interactive)
                current = None
        if current:  # a run that ended in Pstate
            finish_state(rep.state(current), None, given, interactive)
            m = [l for l in transcript if l.startswith("last Pstate:")]
            rep.sleep_back = ("came back; " + m[0][len("last Pstate: "):]) if m else None
    else:
        transcript = run_live(args, rep, given, interactive)

    commit = args.commit or git_commit()
    md = report_md(rep, args, args.date, commit)
    rows = log_rows(rep, args, args.date, commit)
    if args.dry_run:
        print(md)
        print("\n".join(rows))
        return 0 if rep.done or rep.state("sleep") else 1
    os.makedirs(args.report_dir, exist_ok=True)
    path = report_path(args.report_dir, args.date, rep.device)
    with open(path, "w", encoding="utf-8") as f:
        f.write(md + "\n")
    with open(path[:-3] + ".txt", "w", encoding="utf-8") as f:  # what the board said, all of it
        f.write("\n".join(transcript) + "\n")
    if rows:
        add_to_log(args.log, rows)
    print(f"bringup: wrote {os.path.relpath(path, ROOT)}" +
          (f" and {len(rows)} row(s) in {os.path.relpath(args.log, ROOT)}" if rows else
           " (nothing measured: power-log.md unchanged)"))
    return 0 if rep.done or rep.state("sleep") else 1


if __name__ == "__main__":
    sys.exit(main())
