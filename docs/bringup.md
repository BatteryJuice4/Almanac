# The bring-up kit

For the first days with a board (the bare Pimoroni Pico Plus 2 W, then Rev 0): one command that
goes through every part and every power state, and a PC tool that measures each state and
writes it all down. Built 2026-12-21 (the overnight plan, item 4). **Untested on hardware**: the
board side runs on the PC's simulated board (`tests/port/`), the PC side against a fake board.

## The two halves
- **The board's console:** `bringup [parts|power|all] [seconds] [sleep]`
  (`firmware/port/common/bringup.c`). It prints:
  1. every part of the device's table and what it said when it started (`status` has the same);
  2. the port check (`check`, `os/portcheck.c`): time, clock, random numbers, memory, files, display, battery;
  3. tests that make parts do something: the front light ramps 0-100-0 % (watch for an uneven or flickering
     corner), the buzzer sounds for 0.3 s, the motor runs for 0.3 s, the wheel's position, 64 KB written to
     the card, read back and compared (with its speed), Wi-Fi started, a scan, Wi-Fi stopped, **text to
     speech** (below), and whether the IrDA, NFC and torch parts answer;
  4. the power states, each held for the seconds given (10 by default): `awake` (screen showing, light off,
     radios off), `light-50`, `light-100`, `card-read` (reading the card without a pause), `wifi-idle`
     (on, not joined), then with `sleep`, **Pstate** with SRAM0 kept, woken by the timer. Pstate restarts the
     board, so it is always last and USB goes away during it.
  Every line starts with `@` and has fields split by `|` (`bringup.h` lists them); parts a device doesn't
  have say `-`.
- **The PC:** `tools/bringup.py` sends the command, shows the lines, says **NOW: ...** as each state begins,
  and takes each state's current:
  - from a **Power Profiler Kit II** with `--ppk2 auto` (`pip install ppk2-api`; mean and peak over the state,
    leaving out its first second), or
  - typed in: at the end of each state it asks for the mean the PPK2's own window showed (select the state's
    stretch there), or `--readings awake=21.4,sleep=0.21` on the command line.
  After a Pstate sleep it waits for the board's USB to come back and asks `status`, whose line
  `last Pstate: ... retained SRAM check: PASS` goes into the report and the log.

## Stacks (2026-12-31)
`stacks` on the console lists each task's stack, the most of it used so far and what is left (`LOW` under
1 KB). Run it after using the device a while (reading aloud, a Lua app, a sync, Japanese) and write the
figures into `docs/memory-audit.md`. What the code could reach at worst, worked out before the board:
build with `-DPDA_STACK_REPORT=ON` and run `tools/stackuse.py BUILD` (each task against its stack; `--path
NAME` its deepest chain of calls, `--top N` the biggest frames). Calls through pointers are not followed
there, so the figures on the board are the check.

## The speech test (2026-12-30)
`@test speech` opens the card's voice for the user's language (`os/speech.c` `speech_bench`, run in the OS
loop through `os_job_post`, since the console is another task) and makes one sentence's sound without playing
it. It reports how long the voice took to open (both files read from the card, Pico started), how much of the
app heap it took (0 when all of it was lent: the 16 MB board; about 0.6-0.8 MB on the 8 MB one, the Lua arena and
index cache lent too), and the time the sound took to make against its length. Over 100 % fails: the processor
cannot keep up with the speaker, and reading aloud would stutter. It says `-` with no voice on the card (copy
`assets/voices` to `PDA/voices`, or download one in Settings ▸ Voices) or while an app reads aloud.
Estimates before the board: about **1 s to open** US English (1.4 MB at the 1.5 MB/s the simulator assumes for
the card) and about **15-20 % of real time to make it** (3.1 % on a PC with the simulator's unoptimized build,
times the 5.5 that `os/bench.c` puts between that build and the RP2350; Pico's signal stage may use more floating
point than the benchmark, so the board's figure decides). The simulator's script command `speechbench` runs the
same test (its clock does not move during the work, so its times are 0).

**Japanese** (2026-12-31, `docs/voices.md`): when `ja-JP` is on the card and is not the user's voice, a second
line, `speech-ja`, runs the same test on it (`speechbench ja-JP` in the simulator), and adds the most of its own
memory it used ("KB at most": the voice and a run's work). Japanese is the heavy one: its open reads the 1.2 MB
voice a section at a time and the dictionary's pages as words are looked up, and each run's parameters are made
a few dimensions per step (about 8 ms in the simulator, so about 45 ms here is the guess). To note on the board: the percentage, whether it opens on the 8 MB board (it needs about 3.2 MB, the app
heap and both lent areas), and how it sounds.

## What it writes
- `docs/bringup/<date>-<device>.md`: parts, port check, tests, power states, and a **To look at** list (what
  failed, and parts that did not answer); beside it the `.txt` of everything the board said.
- `docs/power-log.md`: one row per measured state, newest first, with the date, the commit, the board, the
  supply and the notes (CLAUDE.md §3 rule 7). States without a reading are left out of the log.
`--dry-run` prints both and writes nothing; `--board` and `--supply` name the rig for the log (say
"bare Pico Plus 2 W baseline" for the bare board, as §5a asks).

## Wiring the meter
USB powers the board, so a meter on the battery line sees nothing while USB is in. Two ways:
1. **USB for data only.** A USB cable (or a small adapter) with VBUS cut, and the PPK2 in **source mode**
   powering the board where the battery goes (VSYS on the bare board, the battery connector on Rev 0):
   `--ppk2 auto --ppk2-mode source --ppk2-volts 3.7`. The console keeps working. To verify: the Pico SDK
   should enumerate without VBUS (it forces the controller's VBUS detect on); the host's USB port must too.
   The awake figures then include the USB interface's own few mA; the sleep figure does not (USB is off
   in Pstate).
2. **No USB at all:** the PPK2 in source or ampere mode, and the run started from the card (below), or by a
   person typing `bringup power 20 sleep` and unplugging USB within the first state.

## A run from the card (no USB)
Built 2026-12-25 (`bringup_from_card()` in `firmware/port/common/bringup.c`). Untested on hardware.
1. On the card, `PDA/bringup/run.txt` with one line, the console's arguments: `power 20 sleep`
   (`wait=45` for a countdown longer than 30 s).
2. In the Power Profiler app, start recording **before** the board gets power (source mode: start the
   recording, then turn the output on).
3. The board starts, the OS comes up, and it finds the file: it renames it `run.done` (so it runs once),
   **beeps**, counts down 30 s (unplug USB now if it is in), **beeps again**, and runs. Every line goes to
   `PDA/bringup/log.txt` after its time in ms since the start.
4. A run ending in Pstate leaves `sleep.pending`; when the board wakes and starts again it adds the
   `last Pstate: ... retained SRAM check: ...` line and `@woke` to the log.
5. Stop the recording, export it as CSV (Timestamp(ms), Current(uA)), copy `log.txt` off the card, and:
   `tools/bringup.py --card-log log.txt --ppk2-csv recording.csv --supply "PPK2 source 3.7 V on VSYS"`.
   The board's 0 ms is the recording's first sample above 1 mA (`--start-ua` to change it, or
   `--offset-ms` to give it); each state's mean and peak leave out its first second. Without a recording,
   `--readings` or the questions work as with `--replay`.
The few ms between power reaching the board and its clock starting are well inside the first second left
out of each state.
Rev 0 could make this easier with a two-pin header in the battery line for the meter: a schematic choice for
the user (the morning list of 2026-12-21).

## The first day, in order
CLAUDE.md §10's bring-up order, with the kit:
1. Look for shorts; power from a current-limited supply (~100 mA); 3.3 V there.
2. Flash (`tools/flash.sh`); the console answers `help`.
3. `tools/bringup.py --what parts --board "bare Pico Plus 2 W baseline"`: on the bare board nearly every part
   is MISSING and that is right; PSRAM (`big memory 8 MB`), `/flash`, the clock check and Wi-Fi must pass. With
   a microSD breakout wired to the card's pins (GP16-21) and the voices on the card, `speech` must pass too: the
   first real figures for reading aloud and the screen reader.
4. Wire the meter (above), then `tools/bringup.py --what power --sleep --ppk2 auto --ppk2-mode source
   --supply "PPK2 source 3.7 V on VSYS"`.
5. On Rev 0, one part at a time (Phase 1's list in `docs/history.md`): fit it, run step 3 again, and its line
   should change from MISSING to present; Hardware Test (the `hwtest` app) checks what needs eyes and fingers
   (the picture, taps landing, keys).
6. Before calling a board good: the sleep figure in `docs/power-log.md` (target ≤ 0.3 mA, §3).
7. On Rev 1, also the checks in `hardware/rev1/TESTING.md` (the battery door's spring pins first).

## Tests
- `unit.test_port` runs `bringup_run` on the simulated board: one `@part` per part, five states each ended,
  64 KB through the card, the light left off.
- `unit.test_port` also runs `bringup_from_card` there: run.txt once, the stamped log, the note after a sleep.
- `tools.bringup` (`tests/tools/test_bringup.py`): the simulated board's run read back (report, log rows
  newest first, a second run the same day, `--dry-run`), then a live run over a pseudo-terminal with a fake
  board that goes quiet in Pstate and answers `status` afterwards; and a card run's log with a made-up
  recording (the start found, a spike in a state's first second left out).
