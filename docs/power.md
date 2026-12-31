# Turning off and waking

How Almanac turns off and wakes (CLAUDE.md §3, Phase 2). Measurements go in
`docs/power-log.md`. Everything on this page is **untested on hardware**.

## Off

"Off" is Pstate with SRAM0 retained (`port/rp2350/pstate.c`). The OS (`os/os.c`
`power_off_now`) saves a resume record (the app to reopen, the alarm slots, when each
background job last ran) and calls `hal_power_off(wake, record)`. The board
(`port/common/power_off.c`) copies the record into `__persistent_data`, turns off the front
light, the panel and its 5 V boost, and EXTCOMIN, stops Wi-Fi, the card and core 1, and
enters Pstate. Waking reboots through `main()`; `os_resume()` reads the record back.

`hal_power_can_off()` is true only when touch or the keypad answered at boot, so a bare
board never turns off with no way back.

The battery running out turns the device off too (`os/lowbatt.h`: the levels, the delays and what
is told when). Test: `tests/ui/lowbatt.txt`.

## Wake sources

powman has **four** GPIO power-up slots (PWRUP0-3, level-triggered) plus a timer alarm.
**Rule for new boards (user, 2026-12-12): every wake line is active low; invert what isn't.** Some
chips (the ESP32-S3) can watch many lines only if all of them wake at the same level. Of ours only
the NFC chip's is active high, and the 2N7002 below already turns it round.

The board has five wake lines:

| Slot | Line | Pin | Level |
|---|---|---|---|
| 0 | Touch PENIRQ | GP38 | low |
| 1 | Keypad INT (also USB VBUS, Qi, charger via the TCA8418, and the NFC IRQ) | GP39 | low |
| 2 | RTC INT (alarm) | GP44 | low |
| 3 | Module INT | GP2 | low |
| timer | AON timer alarm (no slot) | | |

**The NFC IRQ** (GP7, active high, push-pull) has no slot of its own: it drives an
N-MOSFET (**2N7002**, a JLCPCB basic part, ~$0.01; user, 2026-12-08) that pulls the
keypad INT line low (open drain, sharing its pull-up). GP7 stays connected so the
firmware reads which chip it was. Same on Rev 0 and Rev 1 (Rev 1's diode-ORed button
wake line takes this place). Schematic note: the 2N7002's gate is driven from the NFC
chip's domain, which is powered off unless in use or armed; add a 100 kΩ gate pull-down
so it stays off.

A line already at its waking level when turning off would wake at once, so
`hal_power_off()` stays on instead (returns false) and the OS reopens the app.

**Timed wakes** use both the RTC alarm (accurate; whole minutes, so the time is rounded
up) and the AON timer's alarm (needs no slot, but runs from the low-power oscillator, so
it may be early or late: early just turns off again, the RTC covers late). The wake cause
(`hal_power_wake_cause()`) comes from powman's `LAST_SWCORE_PWRUP`: the AON alarm or the
RTC's slot is a timer wake, anything else a user wake.

## Background wakes

`os/bgwake.c` schedules jobs that run while the device is off: Mail's timed checks
(`check_min`, default 30 minutes), the weather-alert check (`os/wxwatch.c`, every 30
minutes, off by default) and the nightly backup (`os/backup.c`, at 3 in the morning, on by
default; it needs no Wi-Fi, so such a wake lasts only as long as the card takes). Each job's last run is an RTC time kept in the resume record,
so the next run is due an interval after the last whatever happens in between.

Turning off, the wake time is the earlier of the next alarm and the next due job (Mail
and weather not while Wi-Fi is off). Woken by the timer with no alarm due, the OS starts
**without the screen** (`os_background()`; `ui_alert` returns at once, news goes to the
notification list), dozes, waits up to 20 s for Wi-Fi, runs every job due within 10
minutes (one wake, one Wi-Fi join), and turns off again, 90 s at most. No Wi-Fi: the jobs
wait 30 minutes more. A tap, a button, USB or a ringing alarm wakes it fully instead.
Test: `tests/ui/bgwake.txt`.

**Cost (estimate, to measure):** a wake of ~10 s at ~70 mA (Wi-Fi joining and TLS) is
~0.2 mAh; every 30 minutes that is ~9 mAh/day, more than the ~7 mAh/day of sleep at
0.3 mA. Mail and weather due near each other share one wake.

## Wake budgets (2026-12-31)

Every wake costs current, so how often the device wakes is tested before the board can measure it:
`tests/power/*.txt` are scripted days in the simulator (left alone; Mail every 30 minutes; Mail with the
Wi-Fi gone; Mail with its server down), and `tools/wakebudget.py` runs each with `--power-log` and counts
**starts** (turning on from off: alarms, background jobs) and **wakes** (idle waits ended while on) against
the budget in the script's first line (`# budget: starts 50 wakes 20`). Over it fails, listing what woke the
device. They run in ctest (`power.*`). Figures 2026-12-31, a day each: left alone 1 start (the backup) and 5
wakes; Mail every 30 minutes 48 starts, 5 wakes; with no Wi-Fi or the server down still 48 starts (a failed
check waits for the next, it does not try every few minutes). A new background job or timer gets a script
here.

## Still to do on the board

- Check the four slots' levels and pulls while off (`docs/power-log.md`).
- The TCA8418 INT must stay low while events are queued; the keypad task drains them.
- The RTC's alarm flag must be cleared after a wake, or RTC INT stays low.
- Wake on NFC tap loses the tap that woke it (the boot probe power-cycles the chip):
  keep the wake state persistent and read the chip's cause first (CLAUDE.md Phase 2).
- Wake time target < 100 ms.
