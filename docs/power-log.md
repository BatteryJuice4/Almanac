# Power log

Every change that may affect sleep current is measured with the Power Profiler Kit II
before it is merged (CLAUDE.md §3 rule 7). Newest first. `tools/bringup.py` adds its rows here by itself
(`docs/bringup.md`).

| Date | Commit | Board / rig | Supply | State | Current | Notes |
|---|---|---|---|---|---|---|
| — | — | Rev 0 + module | | Pstate with a ready module in | *not measured yet* | Expansion (2026-11-21): EXP_3V3 stays on for a ready module through sleep; measure the PDA alone, then with each module, and with none plugged in (EXP_3V3 off, pins high-Z: must equal the no-connector figure) |
| — | — | bare Pico 2 W | | Bluetooth on, phone connected (idle) | *not measured yet* | Phone link (2026-11-21): the phone sets the connection interval. Deep sleep turns Bluetooth off, so Pstate current is unchanged; measure awake-idle with and without a connected phone and keyboard |
| — | — | bare Pico 2 W baseline | | Pstate (SRAM0 on) | *not measured yet* | Board regulator and radio add draw. SDK reference figure for comparison: Pico 2 Pstate (SRAM0 on) ≈ 0.14 mA at 3V3, ≈ 0.25 mA from VSYS (pico_low_power docs) |
