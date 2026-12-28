# Ordering Rev 0

A checklist for ordering the Rev 0 main board from JLCPCB, assembled, plus the parts you fit by hand and the slot
board. Every file named here is in `hardware/rev0/fab/`, made from the board approved on 2026-12-27.

## 1. Before you start

- [ ] **The files match the board.** If anything changed in the board or schematic since the files were made,
      make them again (section 7) before ordering.
- [ ] **Read the pre-order review**, `hardware/FAB-REVIEW.md` (2026-12-28): what was checked, and what to watch.
- [ ] **Order the battery connector early** (JST PH, LCSC C295747): only 27 were in stock on 2026-12-28 (4 needed
      for the 2 assembled boards).
- [ ] **Read the earlier checks** in `README.md` ("Routing" and the sourcing part) if you want the reasons
      behind any choice.

## 2. The PCB order (jlcpcb.com ▸ Order now)

1. Click **Add gerber file** and upload `fab/gerbers.zip`.
2. JLCPCB reads most settings from the files. Check them, and set the rest:

   | Setting | Choose |
   |---|---|
   | Base material | FR-4 |
   | Layers | **4** |
   | Dimensions | 80 x 130 mm (read from the file) |
   | PCB qty | **5** (one revision's learning run, CLAUDE.md §10) |
   | PCB thickness | **1.6 mm** |
   | Specify stackup | JLCPCB's default 4-layer stackup is fine (no impedance-controlled traces on Rev 0) |
   | Surface finish | HASL lead-free, or ENIG for flatter pads (better for the 0.5 mm display connector and the QFNs) |
   | Outer copper weight | 1 oz |
   | Via covering | Tented |
   | Min via hole size / diameter | 0.3 mm / 0.6 mm (the board's only via) |
   | Min track / spacing | 0.15 mm / 0.15 mm (inside JLCPCB's standard limits) |
   | Board outline tolerance, mark on PCB, castellated holes, edge plating | defaults; no castellated holes on this board |
   | Remove order number | your choice: "Specify a location" needs a spot marked on the silkscreen, which this board has not |

3. A **stencil** is optional: JLCPCB's assembly uses its own. Order one only if you want to solder spare boards
   yourself.

## 3. The assembly (same page, PCB Assembly section)

1. Turn on **PCB Assembly**.
2. Choose:
   - **PCBA type: Economic.** Every part JLCPCB places is on the top side.
   - **Assembly side: Top side.**
   - **PCBA qty: 2** (user, 2026-12-28): two boards are enough for testing. The other 3 come bare, as spares or
     for later. The setup fees are the same for 2 as for 5; the saving is the parts for 3 boards, about $83.
   - **Tooling holes: added by JLCPCB.** The board has 3 fiducials; it has no tooling holes of its own.
   - Confirm parts placement: **Yes**. They send a photo of the placement to approve before soldering.
3. Click **Next**, then upload:
   - **BOM:** `fab/jlc_bom.csv` (186 parts in 66 kinds)
   - **CPL (pick-and-place):** `fab/jlc_cpl.csv` (the same 186 parts)
4. **Parts check.** Every line should match its LCSC number. If a part shows **out of stock** or "shortfall":
   - choose to wait or pre-order it, or
   - tell Claude the part, and it will find an equivalent and update the schematic.

   Expect **36 extended kinds**, of which 12 are "preferred" parts with no fee on Economic assembly. The
   other **24 cost $3.07 each in feeder fees, about $74** (JLCPCB's price page, updated 2026-10-22). No basic
   part with the same specifications exists for them (checked 2026-12-28). The NFC parts stay with JLCPCB, not
   hand-fitted, so a fault in NFC can't come from hand soldering (user, 2026-12-28).
5. **Placement preview (the most important check).** Each part is drawn on its pads. Look at the pin-1 mark of
   every part in `fab/orientation_check.csv` (52 parts: chips, diodes, transistors, the crystal, the thermistor,
   J5 and J6):
   - the part's dot or bevel must sit on the pad marked with a dot or 1 on the board drawing;
   - diodes: the band at the cathode, the side marked on the silkscreen.

   JLCPCB's preview can rotate a part. If you turn any, **write down which and by how much** and tell Claude: it
   goes into `ROT_FIX` in `hardware/tools/jlc_cpl.py` so the next export is right.
6. Resistors and capacitors need no check: either way round is fine.
7. Review the quote and order. When JLCPCB sends the **placement photo** for approval (by email, often a day
   later), check the same parts once more before approving.

## 4. The parts you fit by hand

`fab/hand_fit.csv` lists them (24 parts in 12 kinds, per board). **Buy enough for the 2 assembled boards**, plus a
few spares of the small ones. The battery connector needs 4 (2 per board), so the 27 in stock is now plenty.

| Part | Where from | Notes |
|---|---|---|
| U1 Pimoroni Pico Plus 2 W | Pimoroni (or a reseller) | soldered by its castellated pads |
| J3 Molex 54548-1071 (display connector) | DigiKey or Mouser | not at LCSC; 0.5 mm pitch: flux, fine tip |
| C22 Seiko CPH3225A (RTC supercap) | DigiKey or Mouser | not at LCSC; check the + mark against the silkscreen |
| SW1, SW4, SW8 Omron B3U-3000P (side keys) | LCSC C963349 | power and volume, on the back edge |
| SW2, SW3, SW5-SW7, SW9-SW11 PTS810 (front keys) | LCSC C116501 | |
| J1, J10 JST PH 2-pin (battery, Qi) | LCSC C295747 | on the back |
| J4, J7, J8 JST SH 2-pin (front light, NFC antenna, motor) | LCSC C160402 | |
| J11 JST SH 3-pin (brightness wheel) | LCSC C160403 | |
| J2 2-pin header (current meter) | LCSC C42431798 | on the back |
| U14 TSOP38238 (IR receiver) | LCSC C141632 | through-hole |
| BZ1 CUI CMT-8504-100-SMT (buzzer) | LCSC C22359707 | on the back |
| J9 the slot board, with its socket | section 5 | |

**Not fitted on purpose** (leave empty): C29, D16-D20, SW12-SW16.

LCSC parts can be ordered at lcsc.com in the same week, so they ship with JLCPCB's boards if you pick
"combine shipping" there.

## 5. The slot board (`hardware/slot`), a separate order

Its review is in `hardware/slot/README.md`. **Look it over in KiCad yourself first** (`hardware/slot/slot.kicad_pro`).
It's small: two layers and one socket.

### How it differs from the main board

| | Main board | Slot board |
|---|---|---|
| Files | `hardware/rev0/fab/` | `hardware/slot/fab/` |
| Layers, thickness | 4, 1.6 mm | **2, 1.0 mm** |
| Castellated holes | no | **yes** (three edges) |
| Assembly type | Economic | **Standard**: Economic won't assemble a castellated board |
| Edge rails / panel | not needed | **needed** for Standard assembly at this size; the socket's side must stay clear (step 3) |
| Parts JLCPCB fits | 186 | 1: the socket J1 (its two side tabs are through-hole) |
| Fiducials | 3 on the board | none on the board; JLCPCB puts them on the rails |
| Parts you fit by hand | 24 (`hand_fit.csv`) | none |

### Steps

1. In the same JLCPCB cart, add a second PCB: **Add gerber file**, `hardware/slot/fab/gerbers.zip`.
2. PCB settings:

   | Setting | Choose |
   |---|---|
   | Layers | **2** |
   | Dimensions | 30 x 15 mm (read from the file) |
   | PCB qty | 5 |
   | PCB thickness | **1.0 mm**, not 1.6: the socket's height above the main board is worked out for 1.0 mm |
   | Surface finish | the same as the main board; ENIG makes the half holes solder best |
   | **Castellated holes** | **Yes** (adds a fee). If it asks how many edges: 3 |
   | Via covering | Tented |
   | Min via hole / diameter | 0.3 mm / 0.6 mm |
   | Min track / spacing | 0.15 mm / 0.15 mm |

3. **Rails or panel.** At 30 x 15 mm, Standard assembly needs the board in a panel or with edge rails. Let JLCPCB
   make it ("Panel by JLCPCB" or "Edge rails: added by JLCPCB"), and **write this in the order remark**:

   > The connector J1 overhangs the top edge (the 30 mm edge without castellations) by 0.3 mm. Please do not put
   > an edge rail, V-cut or mouse bites on that edge: leave a routed gap of at least 2 mm there. Castellated holes
   > are on the other three edges.

   JLCPCB's engineers usually answer with a drawing of the panel to approve. Check that the socket's side is the
   free one.
4. Turn on **PCB Assembly**, choose **Standard**, **Top side**, **PCBA qty 2** (one for each assembled main
   board), and confirm parts placement: Yes.
5. Upload:
   - **BOM:** `hardware/slot/fab/jlc_bom.csv` (one line: the Samtec HSEC8-120-01-L-RA-TR, LCSC C4808067)
   - **CPL:** `hardware/slot/fab/jlc_cpl.csv` (one row)
6. **Parts check:** C4808067 should match (Standard assembly charges $1.53 feeder fee for every kind). If it's out of stock, buy it from
   Samtec or DigiKey and solder it yourself (skip assembly).
7. **Placement preview:** the socket's **mouth must face the top edge** and overhang it slightly, and its 40 small
   pads must sit on the board's two rows of pads. If it's shown turned or shifted, correct it there, and tell
   Claude by how much (for `ROT_FIX` in `hardware/tools/jlc_cpl.py`). Check the placement photo again before
   approving.
8. Standard assembly has its own setup and stencil fees, higher than Economic's. The quote shows them. If the
   slot board's assembly costs more than it's worth to you, turn it off and solder the socket yourself: an iron
   with a fine tip and flux, the 40 pads first, then the two tabs.
9. Buy one or two spare sockets anyway, in case one gets damaged.

### Fitting it to the main board

Solder the slot board onto the main board's back at J9 by its half holes: hot air, or an iron on each half hole. If
you fit the socket yourself, do that first, before the slot board goes onto the main board.

## 6. Other things to buy for bring-up

- The display (Sharp LS044Q7DH01) and its FPC, the 4-wire resistive touch panel, a BL-5C-style battery, the
  brightness thumbwheel, the coin vibration motor, the front-light LEDs, the NFC antenna and Qi coil (see
  `docs/Almanac_Parts_List.xlsx`).
- A current-limited bench supply (start at about 100 mA) and the Power Profiler Kit II for sleep current.
- The bring-up order is in CLAUDE.md §10 and `docs/bringup.md`.

## 7. Making the files again (after any board or schematic change)

```bash
python3 hardware/tools/jlc_bom.py hardware/rev0/rev0.kicad_sch -o hardware/rev0/fab
python3 hardware/tools/jlc_cpl.py hardware/rev0/rev0.kicad_pcb hardware/rev0/fab/jlc_bom.csv -o hardware/rev0/fab
hardware/tools/jlc_gerbers.sh hardware/rev0/rev0.kicad_pcb hardware/rev0/fab
```

For the slot board:

```bash
python3 hardware/tools/jlc_bom.py hardware/slot/slot.kicad_sch -o hardware/slot/fab --assemble J1
python3 hardware/tools/jlc_cpl.py hardware/slot/slot.kicad_pcb hardware/slot/fab/jlc_bom.csv -o hardware/slot/fab
hardware/tools/jlc_gerbers.sh hardware/slot/slot.kicad_pcb hardware/slot/fab
```

Then run DRC again (`kicad-cli pcb drc --refill-zones` on each board) and commit the new files.
