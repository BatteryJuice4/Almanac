# Almanac case and buttons

The 3D-printed case and swappable buttons go here, as STEP (and the CAD source, STL or 3MF for printing).
**Licence: CC BY-SA 4.0** ([LICENSE](LICENSE)): print, remix and sell your own colours, cases and button designs;
credit Almanac and share changed models under the same licence (user, 2026-12-28).

Rules for every model (user, 2026-12-28; `docs/decisions.md`):
- **Prints without supports.** Print services charge for removing supports, or refuse. Flat faces down, chamfers
  rather than overhangs, slopes of 45° or less, short bridges only.
- **PETG and ASA.** ASA looks smoother; both survive falls better than PLA. Colours sold through a print service
  (Slant 3D offers PETG, not ASA) are ones that look good in PETG.
- **Fits both home printers and services.** Fit tolerances kept in one place so they can be tuned; heat-set
  brass inserts for screws, not printed threads.
- **Button packs:** the buttons are separate parts, swappable, sold in other colours.
- Built around the boards' STEP exports (`../rev0/rev0.step`; the final board's when it exists). The outline, holes
  and connector positions are fixed for it.
- Cases sold for the device: check the material's flame rating (`docs/licensing.md` section 5).

## Rev 1 test case (2026-12-28, first draft: not printed yet)

![views](img/rev1-views.png)
![3D](img/rev1-3d.png)
![inside](img/rev1-inside.png)

`case.py` builds it from `../rev1/mech.py` (Rev 1's mechanical layout) with build123d:
`~/.venvs/cad/bin/python hardware/case/case.py --check` (install: `uv venv ~/.venvs/cad` and
`uv pip install --python ~/.venvs/cad/bin/python build123d`). It writes `rev1/front`, `back`, `door`, `keys` as STEP
(to edit) and STL (to print), and `assembly.step` with stand-ins for the board, panel, battery, speakers, USB-C,
jack, socket and a flush cartridge; `--check` reports any overlap between the case and them (clean now).
Pictures: `render/` (three.js, as the concept renders).

The microphone (2026-12-31): a 1.0 mm pinhole in the bottom face 7.5 mm right of the USB-C's centre, fed by a short
duct under the board's back from the hole under the microphone (`mech.py` MIC); put foam on the duct's walls so it
seals against the board. Not in the pictures yet.

- **86 x 136 x 18.0 mm.** Two shells meet at the board's front face; a tongue on the back shell locates the front.
  Four M2 screws from the back (M2 x 14, pan head) into heat-set inserts (3.2 mm, 4 mm long) in the front shell; the
  board is clamped between the posts.
- **Front shell** (printed face down): the window over the viewing area with a 45° bevel, a frame round the
  panel (gaps for its FPC and the touch tail), the key holes with 45° seats, the card-slot and infrared-window
  notches open toward the seam (no bridges).
- **Back shell** (printed back down): the module bay open to the top, the lip over its lower 10 mm (on the bed),
  end walls each side of the socket, a springy strip with a 45° bump in each bay wall (the click detent), the
  battery opening bevelled 45° for the door, ribs round the cell, speaker cradles with ducts to the grilles, USB-C
  with a 1 mm recess for the plug's moulding, a teardrop hole for the jack, side-key and wheel openings.
- **Door**: bevelled edges, two tabs at the top and a latch at the bottom. Inside it: the NFC + Qi coil glued in a
  frame, the cell's lower rib, and a pedestal for the coil's tab, whose two spring blocks press on gold pads on the
  board (decisions 2026-12-28), so the coil stays with the door when the battery is swapped. **Keys**: app keys and the d-pad print
  top face down (their cone flanges are 45° overhangs), the d-pad rocks on a pivot over the board's centre; side
  keys have a flange inside the wall. The d-pad (user, 2026-12-28) stays round, with a **cross groove** across its
  top, as old game pads have, and a **dip in the middle** for the thumb (`mech.py` DPAD_TOP: groove 4.0 wide,
  0.5 deep with 45° sides, a 1.5 mm rim; dip 6 mm across, 0.8 deep). A groove, not a raised cross, because the cap
  prints top face down: a groove needs no support. Close-up: `img/rev1-keys.png`.
- Fit values are in `FIT` at the top of `case.py` (slide 0.2, keys 0.25, panel 0.3): tune them with test prints.
- **Parts the case is built round** (decisions 2026-12-28): speakers 2015BOXCF (20 x 15 x 4.2, openings on a long
  side, ducts to the grilles), the Alps RK10J thumbwheel (knob 1 mm out of the left side at y 30), the AM loopstick
  SL4X30MW100T in two saddles, the TSOP75238TR receiver and TFDU4101 in the infrared notch.
- **Detent test:** print `rev1/detent-coupon.stl` (four bay pieces, bumps 0.4 / 0.6 / 0.8 / 1.0 mm, 1 to 4 holes
  in the floor, and a cartridge edge), push the edge through each, and set `DETENT["depth"]` in `mech.py`.
- **Open:** checks on samples: the speaker's port side, the spring blocks' heights; whether the door's latch holds
  the springs' 4.7 N (`../coiltab/README.md`).
