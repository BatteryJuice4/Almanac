# Power log

Every change that may affect sleep current is measured with the Power Profiler Kit II
before it is merged (CLAUDE.md §3 rule 7). Newest first.

| Date | Commit | Board / rig | Supply | State | Current | Notes |
|---|---|---|---|---|---|---|
| — | — | bare Pico 2 W | | Bluetooth on, phone connected (idle) | *not measured yet* | Phone link (2026-11-21): the phone sets the connection interval. Deep sleep turns Bluetooth off, so Pstate current is unchanged; measure awake-idle with and without a connected phone and keyboard |
| — | — | bare Pico 2 W baseline | | Pstate (SRAM0 on) | *not measured yet* | Board regulator and radio add draw. SDK reference figure for comparison: Pico 2 Pstate (SRAM0 on) ≈ 0.14 mA at 3V3, ≈ 0.25 mA from VSYS (pico_low_power docs) |
