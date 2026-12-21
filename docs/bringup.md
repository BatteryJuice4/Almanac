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
     the card, read back and compared (with its speed), Wi-Fi started, a scan, Wi-Fi stopped, and whether the
     IrDA, NFC and torch parts answer;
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
2. **No USB at all:** the PPK2 in source or ampere mode, and the board started from a script on the card
   (not built: say if wanted) or by a person typing `bringup power 20 sleep` and unplugging USB within the
   first state. Simplest for the sleep figure alone.
Rev 0 could make this easier with a two-pin header in the battery line for the meter: a schematic choice for
the user (the morning list of 2026-12-21).

## The first day, in order
CLAUDE.md §10's bring-up order, with the kit:
1. Look for shorts; power from a current-limited supply (~100 mA); 3.3 V there.
2. Flash (`tools/flash.sh`); the console answers `help`.
3. `tools/bringup.py --what parts --board "bare Pico Plus 2 W baseline"`: on the bare board nearly every part
   is MISSING and that is right; PSRAM (`big memory 8 MB`), `/flash`, the clock check and Wi-Fi must pass.
4. Wire the meter (above), then `tools/bringup.py --what power --sleep --ppk2 auto --ppk2-mode source
   --supply "PPK2 source 3.7 V on VSYS"`.
5. On Rev 0, one part at a time (Phase 1's list in `docs/history.md`): fit it, run step 3 again, and its line
   should change from MISSING to present; Hardware Test (the `hwtest` app) checks what needs eyes and fingers
   (the picture, taps landing, keys).
6. Before calling a board good: the sleep figure in `docs/power-log.md` (target ≤ 0.3 mA, §3).

## Tests
- `unit.test_port` runs `bringup_run` on the simulated board: one `@part` per part, five states each ended,
  64 KB through the card, the light left off.
- `tools.bringup` (`tests/tools/test_bringup.py`): the simulated board's run read back (report, log rows
  newest first, a second run the same day, `--dry-run`), then a live run over a pseudo-terminal with a fake
  board that goes quiet in Pstate and answers `status` afterwards.
