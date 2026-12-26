#!/usr/bin/env python3
"""tools/bringup.py (docs/bringup.md): test_bringup.py TEST_PORT

1. The simulated board's own run (`test_port bringup`) read back from a file: the report has
   every part, and power-log.md gets one row per measured state, newest first.
2. A live run over a pseudo-terminal against a fake board that goes quiet in Pstate and answers
   `status` when it is back: the sleep's reading and the retained-RAM line reach the log.
3. A run from the card (no USB): its time-stamped log and a PPK2 recording exported as CSV, the
   board's start found in the recording, each state measured without its first second.
"""
import os
import pty
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOL = [sys.executable, str(ROOT / "tools" / "bringup.py")]
LOG = """# Power log

| Date | Commit | Board / rig | Supply | State | Current | Notes |
|---|---|---|---|---|---|---|
| — | — | old row | | Pstate | *not measured yet* | kept |
"""


def run(*args, want=0):
    r = subprocess.run([*TOOL, *map(str, args)], capture_output=True, text=True, stdin=subprocess.DEVNULL,
                       timeout=120)
    out = r.stdout + r.stderr
    assert r.returncode == want, f"{args}: {r.returncode}, wanted {want}\n{out}"
    return out


def replay(test_port, tmp):
    lines = subprocess.run([test_port, "bringup"], capture_output=True, text=True, timeout=120).stdout
    run_txt = tmp / "run.txt"
    run_txt.write_text(lines)
    parts = sum(1 for l in lines.splitlines() if l.startswith("@part "))
    assert parts >= 10, lines
    log = tmp / "power-log.md"
    log.write_text(LOG)
    out = run("--replay", run_txt, "--readings", "awake=21.4,light-50=35,light-100=52.5,card-read=40",
              "--log", log, "--report-dir", tmp / "rep", "--date", "2026-12-21", "--commit", "abc1234",
              "--board", "test board", "--supply", "bench 3.7 V")
    assert "4 row(s)" in out, out
    rep = (tmp / "rep" / "2026-12-21-test.md").read_text()
    assert rep.count("\n| ") >= parts + 1 + 10, rep  # parts, checks, tests, states
    assert "| awake | 0 s | awake, screen showing, light off, radios off | 21.4 mA |" in rep, rep
    assert "| sleep |" in rep and "*not measured*" in rep, rep  # the PC's port has no Pstate
    # nothing failed on the simulated board; its NFC chip is missing on purpose (test_start)
    assert "## To look at\n\n- NFC (ST25R3916B): did not answer (SPI 1" in rep, rep
    rows = log.read_text().split("\n")
    i = rows.index("|---|---|---|---|---|---|---|")
    assert rows[i + 1].startswith("| 2026-12-21 | abc1234 | test board | bench 3.7 V | awake, screen"), rows
    assert "21.4 mA" in rows[i + 1] and "52.5 mA" in rows[i + 3], rows
    assert rows[i + 5].startswith("| — | — | old row"), rows  # the old rows after the new
    assert "\n@bringup 1|test|PC|" in (tmp / "rep" / "2026-12-21-test.txt").read_text(), "transcript"
    # a second run the same day: its own file; --dry-run writes nothing
    run("--replay", run_txt, "--log", log, "--report-dir", tmp / "rep", "--date", "2026-12-21")
    assert (tmp / "rep" / "2026-12-21-test-2.md").exists()
    before = log.read_text()
    out = run("--replay", run_txt, "--readings", "awake=1", "--log", log, "--report-dir", tmp / "rep2",
              "--dry-run")
    assert log.read_text() == before and not (tmp / "rep2").exists() and "# Bring-up: test" in out, out


BOARD = """@bringup 1|rev0|RP2350|8
@part clock (RV-3032-C7)|present|I2C 0x51
@check clock|ok|a second took 1000 ms
@test card|FAILED|cannot write (-5): is a card in?
@state awake|1|awake, screen showing, light off, radios off
@state-end awake
@state sleep|1|Pstate, SRAM0 kept, woken by the timer (the board restarts; USB goes away)
"""


def fake_board(master, seen):
    buf = b""
    while True:
        try:
            chunk = os.read(master, 1024)
        except OSError:
            return
        if not chunk:
            return
        buf += chunk
        while b"\n" in buf or b"\r" in buf:
            cut = min(i for i in (buf.find(b"\n"), buf.find(b"\r")) if i >= 0)
            line, buf = buf[:cut].decode(), buf[cut + 1:]
            if not line.strip():
                continue
            seen.append(line)
            if line.startswith("bringup"):
                for l in BOARD.splitlines():
                    os.write(master, (l + "\r\n").encode())
                    time.sleep(0.05)
            elif line == "status":
                os.write(master, b"device rev0\r\nPstate sleeps since cold boot: 1, last boot was a Pstate "
                                 b"wake\r\nlast Pstate: 1004 ms (requested 1000 ms), retained SRAM check: "
                                 b"PASS\r\n> ")


def live(tmp):
    master, slave = pty.openpty()
    path = os.ttyname(slave)
    seen = []
    threading.Thread(target=fake_board, args=(master, seen), daemon=True).start()
    log = tmp / "live-log.md"
    log.write_text(LOG)
    t0 = time.time()
    out = run("--port", path, "--seconds", "1", "--sleep", "--readings", "awake=20.1,sleep=0.212", "--log", log,
              "--report-dir", tmp / "live", "--date", "2026-12-22", "--commit", "def5678")
    assert time.time() - t0 < 30, "too slow"
    assert seen[0] == "bringup all 1 sleep" and "status" in seen, seen
    rep = (tmp / "live" / "2026-12-22-rev0.md").read_text()
    assert "came back; 1004 ms (requested 1000 ms), retained SRAM check: PASS" in rep, rep
    assert "## To look at\n\n- card: cannot write (-5): is a card in?\n" in rep, rep
    assert "**1 ok, 0 not here, 1 failed**; the run ended in Pstate sleep" in rep, rep  # counted here
    text = log.read_text()
    assert "| 2026-12-22 | def5678 | rev0 |  | Pstate, SRAM0 kept" in text and "0.212 mA" in text, text
    assert "retained SRAM check: PASS |" in text, text
    assert "came back" in out, out
    os.close(slave)
    os.close(master)


CARD_LOG = """1200 @card 1|2|5|1|30
31300 @bringup 1|rev0|RP2350|8
31310 @state awake|5|awake, screen showing, light off, radios off
36310 @state-end awake
36320 @state light-50|5|awake, light at 50 %
41320 @state-end light-50
41330 @state sleep|5|Pstate, SRAM0 kept, woken by the timer (the board restarts; USB goes away)
900 last Pstate: 5004 ms (requested 5000 ms), retained SRAM check: PASS
905 @woke
"""


def card(tmp):
    (tmp / "log.txt").write_text(CARD_LOG)
    rows = ["Timestamp(ms),Current(uA)"]
    power_on = 750.0  # where the board's 0 ms is in the recording
    for ms in range(0, 50000):
        b = ms - power_on  # the board's own time
        if b < 0:
            ua = 0.3
        elif b < 31310:
            ua = 25000
        elif b < 36310:
            ua = 90000 if b < 31310 + 500 else 20000  # a spike in the first second: left out
        elif b < 41330:
            ua = 35000
        else:
            ua = 210
        rows.append(f"{ms},{ua}")
    (tmp / "rec.csv").write_text("\n".join(rows) + "\n")
    log = tmp / "card-log.md"
    log.write_text(LOG)
    out = run("--card-log", tmp / "log.txt", "--ppk2-csv", tmp / "rec.csv", "--log", log, "--report-dir",
              tmp / "card", "--date", "2026-12-25", "--commit", "abc0001", "--supply", "PPK2 source 3.7 V")
    assert "start at 750.0 ms" in out, out  # the first sample above 1 mA
    rep = (tmp / "card" / "2026-12-25-rev0.md").read_text()
    assert "| awake | 5 s | awake, screen showing, light off, radios off | 20.0 mA |" in rep, rep
    assert "| light-50 | 5 s | awake, light at 50 % | 35.0 mA |" in rep, rep
    assert "0.210 mA" in rep and "came back; 5004 ms (requested 5000 ms), retained SRAM check: PASS" in rep, rep
    assert "PPK2 recording" in log.read_text(), log.read_text()
    # no recording: the readings typed in, as with --replay; the time stamps are not in the transcript
    run("--card-log", tmp / "log.txt", "--readings", "awake=19", "--log", log, "--report-dir", tmp / "card2",
        "--date", "2026-12-25")
    assert "\n@state awake|5|" in (tmp / "card2" / "2026-12-25-rev0.txt").read_text()


def main():
    with tempfile.TemporaryDirectory() as d:
        tmp = Path(d)
        replay(sys.argv[1], tmp)
        live(tmp)
        card(tmp)
    print("ok")


if __name__ == "__main__":
    main()
