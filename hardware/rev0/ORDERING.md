# Ordering Rev 0

A checklist for ordering the Rev 0 main board from JLCPCB, assembled, plus the parts you fit by hand and the slot
board. Every file named here is in `hardware/rev0/fab/`, made from the board approved on 2026-12-27.

## 1. Before you start

- [ ] **The files match the board.** If anything changed in the board or schematic since the files were made,
      make them again (section 7) before ordering.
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
   - **PCBA qty:** 2 to 5. Assembling fewer than you order is cheaper. The rest come bare.
   - **Tooling holes: added by JLCPCB.** The board has 3 fiducials; it has no tooling holes of its own.
   - Confirm parts placement: **Yes**. They send a photo of the placement to approve before soldering.
3. Click **Next**, then upload:
   - **BOM:** `fab/jlc_bom.csv` (186 parts in 66 kinds)
   - **CPL (pick-and-place):** `fab/jlc_cpl.csv` (the same 186 parts)
4. **Parts check.** Every line should match its LCSC number. If a part shows **out of stock** or "shortfall":
   - choose to wait or pre-order it, or
   - tell Claude the part, and it will find an equivalent and update the schematic.

   Expect about **23 extended parts** at about $3 each in setup fees. That is normal for this board: the
   README's sourcing section explains why no cheaper basic parts exist for them.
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

`fab/hand_fit.csv` lists them (24 parts in 12 kinds). Buy a few spares of the small ones.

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
| J9 the slot board | section 5 | |

**Not fitted on purpose** (leave empty): C29, D16-D20, SW12-SW16.

LCSC parts can be ordered at lcsc.com in the same week, so they ship with JLCPCB's boards if you pick
"combine shipping" there.

## 5. The slot board (`hardware/slot`), a separate PCB order

- It is a small 30 x 15 mm, 2-layer, **1.0 mm** board with **castellated holes**. Turn on JLCPCB's castellated
  option.
- **Its Gerbers aren't made yet.** Ask Claude for them, and for the slot board's own review, before ordering it.
  Its README says it has not been reviewed by you yet.
- Its socket, the Samtec HSEC8-120 (LCSC C4808067), is soldered on by hand: first the socket to the slot board,
  then the slot board onto the main board's back.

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

Then run DRC again (`kicad-cli pcb drc --refill-zones hardware/rev0/rev0.kicad_pcb`) and commit the new files.
