# Pre-order review: Rev 0 main board and slot board (2026-12-28)

**Verdict: ready to order**, once the two fixes below are in (they are: commit of this review). Ordering steps:
`rev0/ORDERING.md`.

## Fixed in this review

| What | Why it mattered | Fix |
|---|---|---|
| U15 (IrDA) was **TFDU4101-TT3** (LCSC C52862) | Vishay data sheet 81288 rev 2.5, ordering table: TT3 is "oriented in carrier tape for **top view** surface mounting", TR3 for **side view**. Our footprint is the side-view one (Fig. 4), so the machine would have placed it wrong | now **TFDU4101-TR3, LCSC C222419** (8,574 in stock) in `gen.py`, the schematic and the board |
| No name or revision on the main board's silkscreen | 5 boards per revision: you need to tell them apart later | "Almanac Rev 0  2026-12" on the back, under the battery label; DRC unchanged |
| Main board vs schematic: 225 parity notes | the 11 not-fitted parts weren't marked "do not populate" on the board, the 4 mounting holes weren't marked board-only, and the footprints lacked the part-number fields | synced from the schematic; 5 notes left, all footprint descriptions only our own footprints carry |

(Earlier the same day: the side keys' part number, the socket's placement point, J5/J6/U15 placed by body centre.)

## What was checked

| Check | Main board | Slot board |
|---|---|---|
| ERC | 0 | 0 |
| DRC (zones refilled) | 0 unconnected, 0 copper errors; 4 silk-over-copper warnings (pin-1 marks of U10/U12/U13/U16, trimmed by the fab), U1's library note | 0 |
| Schematic parity | 5 description notes (above) | 0 |
| Fab files made again from the boards and compared | identical, but the new back silkscreen and U15's BOM line | identical |
| Zips = their folders | yes (16 files) | yes (14 files) |
| Gerber analyzer | complete, 4 layers, 80 x 130 mm, 1378 vias; 2 paste warnings (vias counted as pads) | complete, 2 layers, 30 x 15 mm, 40 half holes; 1 paste warning (same) |
| Pick-and-place vs board | 186 parts, all on the top, rotations equal to the board's; every position on its pads but J5, J6, U15, placed by body centre on purpose | 1 part, on its pads |
| BOM vs LCSC (every number looked up: part, package, description, stock for 5 boards) | 66 lines match; all in stock | 1 line, in stock (50) |
| kicad-happy: schematic, PCB `--full`, cross-check, EMC, thermal, SPICE, release gate | same findings as the accepted ones in `rev0/README.md` | same as `slot/README.md` |

**Release gate.** Slot board: WARN (EMC heuristics, no "Rev" word; it says "0.1"). Main board: FAIL on three items,
none real:
- "156 parts missing MPN": the passives carry LCSC numbers instead, which is what JLCPCB orders by; every BOM line
  has one.
- "RV1 has no footprint": the brightness thumbwheel, off the board on its cable.
- "235 vs 223 parts": the analyzer's count. KiCad's own parity check finds no missing or extra part.

**Open items closed.**
- *SRV05-4 pinout (D24, D25):* pins 1/3/4/6 I/O, 2 GND, 5 VDD in the schematic, the standard SRV05-4 pinout.
- *Front-light inductor L3 (Sunlord SWPA3015S on a Taiyo NR3015 land):* KiCad's own Sunlord SWPA3015S footprint
  (from Sunlord's catalogue) has the same 0.8 x 2.7 mm pads, 0.05 mm further out each side: no change needed.
- *Pull-up notes:* U1 3V3_EN is held low on purpose (power option A, R1 0 Ω), and the BQ25185 biases TS itself.

## Watch when ordering

- **Low stock:** the battery and Qi JST PH connector (C295747, hand-fitted) has **27** at LCSC: you need 4 for
  the 2 assembled boards (10 for all 5). Order it early. The slot socket (C4808067) has 50, and TPS61160 (U6) 510: enough.
- **36 extended part kinds** on the main board's BOM, 1 on the slot board. 12 of the 36 are JLCPCB "preferred"
  parts with no fee on Economic assembly; the other 24 cost $3.07 each (about $74). **Assemble 2 of the 5
  boards** (user, 2026-12-28): the fees stay the same, the parts for 3 boards (about $83) are saved.
- **Placement preview:** the 52 parts in `rev0/fab/orientation_check.csv`, and the slot socket's mouth to the top
  edge.
- **Slot board:** Standard assembly (castellations), and no rail on the socket's side (`rev0/ORDERING.md` section 5).

## Not done

- Datasheet sync for every part: the review used the data sheets cited in the READMEs (TI, Vishay, Micro Crystal,
  Seiko, Samtec) and LCSC's part records.
- A lifecycle (end-of-life) audit through the distributors' APIs: no API keys here. LCSC stock was checked instead.
- A test fit of the STEP model in the case (CLAUDE.md §10): there is no case model yet.
