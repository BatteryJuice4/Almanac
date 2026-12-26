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
main board) and the BOM notes. Not reviewed by the user, not ordered.
