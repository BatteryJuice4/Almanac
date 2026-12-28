# The coil tab

![top](img/coiltab-top.png) ![bottom](img/coiltab-bottom.png)

A small board in Rev 1's battery door (2026-12-28). The NFC + Qi coil is glued inside the door (user's choice, so
a battery swap leaves it in place); its four leads are soldered to this tab, and the tab's two spring blocks press
on gold pads on the main board's back when the door is closed: **J1 on J121 (Qi), J2 on J7 (NFC)**, pin 1 on pad 1.

- **Board:** 24 x 6.5 mm, 2 layers, **0.8 mm**, ENIG (gold: the coil's leads solder easily, and it matches the
  main board's contact pads). Two 1.2 mm holes sit on the door's locating pins (`../case/case.py`, the pedestal).
- **J1, J2:** Xin Yang Ze YZ188815093P-02025-03 (LCSC C5200667), two spring pins at 2.54 mm in a 5.3 x 2.5 mm
  housing, through-hole; its tails are 0.8 long, flush with the board. Working height 7.00 mm above the tab, so
  the tab's top is 7.0 mm below the main board's back (`../rev1/mech.py` SPRING, TAB).
- **J3:** four solder pads for the leads, above each pin: 1-2 the Qi coil (TDK WR222230-26M8-G), 3-4 the NFC
  loop. Tracks 0.8 mm (Qi carries up to about 0.5 A). No ground on the tab: the coil and the loop float here as
  they did on plugs.
- **Which way round:** the tab's part side faces the main board's back, so seen from the front it reads as in the
  top picture: pin 1 of each block on the left. On the main board, J121 and J7 go on the back with **pad 1 on the
  left seen from the front** (their footprint, `almanac:ContactPads_1x02_P2.54mm`, is placed flipped: check it at
  Rev 1's layout).
- **Assembly:** by hand, with the coil: solder the blocks, then the leads (short, along the tab's top edge), glue
  the coil in the door's frame and press the tab onto the pedestal's pins.
- **Force:** each pin pushes 120 g at working height, so the four push the door outward with about 4.7 N. The
  door's latch must hold that: try it on the first print; lighter pins (about 50 g) are the fallback.
- **Testing:** the list for these pins (gap, latch, tips on the pads, resistance, Qi and NFC through them, battery
  swaps) is in `../rev1/TESTING.md`.

Files: `gen.py` writes `coiltab.kicad_sch` and, with `--pcb`, `coiltab.kicad_pcb` placed and routed (it refuses
to overwrite the board without `--force`); `fab/gerbers.zip` (copper, mask, silk, outline, drill), `fab/bom.csv`,
`coiltab.step`, `img/`.

**Checks (2026-12-28):** ERC 0; DRC 0 violations, 0 unconnected, schematic parity clean. kicad-happy schematic,
PCB (`--full`) and cross-check: nothing blocks. Accepted: *PM-002* (the blocks and the lead pads 0.5 mm from the
edge: the board is only as big as they need, copper stays 0.4 mm or more from the edge), *TE-001* (no test points:
the springs are the contacts), *DS-002* (the blocks' drawing is the datasheet, read for the footprint). EMC,
thermal and SPICE don't apply: four wires, no parts that switch, dissipate or filter. Not ordered.
