# The slot board

The cartridge socket on a small board of its own (user, 2026-12-25), soldered onto the main board's back by its
castellated edge. Why: it lifts the cartridge 1 mm, so a module has about 2.6 mm for parts on its inner face instead
of 1.6 mm; and a later socket (another make, more contacts) needs only a new slot board, not a new main board.

- **J1:** Samtec HSEC8-120-01-L-RA (LCSC C4808067; the final board's is the -S, 30 µ" gold), 2 x 20 at 0.8 mm,
  its mouth overhanging the front edge by 0.30 mm (Samtec's layout). Pin order: `docs/expansion.md`.
- **J2:** the board's edge: 40 castellated pads (0.6 mm half holes) at 1.27 mm, one per socket pin. Pins 1-9 up the
  right side (pin 1 near the mouth), 10-31 along the back edge, 32-40 down the left side, seen from the socket's side.
- **Board:** 30 x 15 mm, 2 layers, **1.0 mm** thick. Order with JLCPCB's castellated-hole option.
- **On the main board:** J9 (`almanac:SlotBoard_Land_40` in `../rev0/almanac.pretty`) has the matching pads and
  clearance holes for the socket's locating posts (they reach about 1.5 mm below its seat) and soldered tabs.
  Solder the socket to the slot board first, then the slot board to the main board (hot air or an iron on each
  half hole). Keep the main board's back under it free of exposed copper but J9's pads.
- **Heights:** the card's centre line is 3.00 mm above the socket's seat (Samtec's `hsec8-1xx-xx-x-ra-xx-xx-mkt.pdf`
  Fig. 1), so 4.0 mm above the main board.

Files: `gen.py` writes `slot.kicad_sch` and, with `--pcb`, the first `slot.kicad_pcb` (it refuses to overwrite it
without `--force`; the board is the source now that it is routed); `img/slot-top.png`, `img/slot-bottom.png`,
`slot.step`.

**Routed 2026-12-26** with Freerouting (`../tools/route.py`), then by hand: tracks 0.15 mm (power 0.3 mm), 0.15 mm
gaps, 0.6/0.3 mm vias, tented on both sides (the underside lies on the main board); GND poured on both layers
(`../tools/pour.py`). Fixes after Freerouting: track ends trimmed back inside their castellations so they keep off
the edge; six short pieces it ran *outside* the board edge between neighbouring same-net pads replaced by links
0.6 mm inside. Rules for this board: copper to edge 0.3 mm (JLCPCB's minimum for a routed edge; castellations put
copper at the edge by design) and one thermal spoke allowed (three edge pads can only get one). **DRC: 0
violations, 0 unconnected.** ERC 0; kicad-happy: "VBAT has no declared source" (it only passes through from the
main board) and the BOM notes.

**Review and fab files (2026-12-28).** ERC 0; DRC 0 violations, 0 unconnected, and schematic parity now clean too
(the footprints were given the symbols' MPN, LCSC, Fit and Note fields). kicad-happy, every analyzer: schematic,
PCB (`--full`), cross-check, EMC, thermal, SPICE, Gerbers. Nothing blocks ordering; accepted, with reasons:
- *PM-002 (J1 over the edge, J2 at the edge):* by design: the socket's mouth overhangs 0.30 mm (Samtec's layout),
  and castellations are at the edge.
- *EMC GP-001 / RP-001 (signals without a plane under them, layer changes without a ground via), CK-003 (X_SCK near
  the connectors):* a 2-layer board whose lower half is all fan-out on both layers. The tracks are 6-10 mm long,
  the signals slow (I2C, UART, SPI at a few MHz), GND is one piece on both layers with 19 vias, and the
  board is a connector to a connector. Heuristic findings: no change.
- *CC-002 (0.15 mm signals), TE-001 (no test points; the castellations are the probe points), FD-001 (no
  fiducials: a bare board, the socket fitted by hand), RS-001 (VBAT passes through from the main board),
  DS-002 / SS-002 (J2 is the board's own edge, so it has no part number).*
- Thermal: no part dissipates power. SPICE: no circuits to simulate. Gerbers: complete, 30 x 15 mm, 2 layers;
  40 plated 0.6 mm half holes, 2 plated 0.81 mm (the socket's tabs), 2 unplated 1.4 mm (its posts), 19 vias.
- Castellations against JLCPCB's rules: 0.6 mm holes at 1.27 mm, so 0.67 mm between them (their minimum is
  0.6 mm hole and 0.6 mm gap; one of their guides says 0.5 mm); the nearest is 1.7 mm from a corner (minimum 1.0 mm).
- Not done: a datasheet sync (only Samtec's drawing, already used for the footprint) and the lifecycle check.

**Fab files:** `hardware/tools/jlc_gerbers.sh hardware/slot/slot.kicad_pcb hardware/slot/fab` writes `fab/gerbers/`
and `fab/gerbers.zip`; `jlc_bom.py slot/slot.kicad_sch -o slot/fab --assemble J1` and `jlc_cpl.py` the BOM and
pick-and-place for JLCPCB to fit the socket (the CPL places it by its body's centre, 5.7 mm in from its origin at the
mouth). J2, the board's own edge, is now kept out of the BOM and the position files. Ordering:
`../rev0/ORDERING.md` section 5 (Standard assembly: Economic won't take castellations; keep rails off the socket's
side). Not reviewed by the user yet.
