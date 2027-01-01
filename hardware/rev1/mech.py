#!/usr/bin/env python3
"""Rev 1's mechanical layout: every part the case touches, in one place (2026-12-28).

Rev 1 has no board layout yet (it waits for the final chip); this file is what its layout must keep, and what the
case (`hardware/case/case.py`) is built around. Each place says where it comes from: Rev 0's approved board
(`hardware/rev0/rev0.kicad_pcb`, outline and connector places approved 2026-12-25), the user's decisions
(`docs/decisions.md`), or a part's drawing. `python3 mech.py` prints the list and checks it against Rev 0's board.

Units mm. Board coordinates as Rev 0's place.py: seen from the front (the screen side), x right from the board's
left edge, y down from its top edge. The case is 3 mm bigger on every side: case x = board x + 3. Heights z from
the case's back face (0) to its front face (18.0): the board's back face at 10.0, its front face at 11.6.
"""

BOARD = dict(w=80.0, h=130.0, t=1.6, corner=3.0)              # Rev 0's outline (approved 2026-12-25)
# A tab on the bottom edge under the USB-C (user, 2026-12-28): the socket keeps its place (front 1.6 past the main
# edge) and its front shell legs, which end 0.25 mm from that edge, get 1.25 mm of board round them (0.5 is the
# rule). 1.0 deep: the case's inside wall is 1.4 beyond the edge. Corners 0.5 round (the router's bit).
USB_TAB = dict(x0=34.0, x1=46.0, depth=1.0, r=0.5)
# 18.0 mm: the user's 17-18 mm (decisions 2026-12-25); 17.5 left no room for the touch layer over the panel.
CASE = dict(w=86.0, h=136.0, d=18.0, margin=3.0, wall=1.6, back=1.4, front=1.2, corner=3.2)
Z_BOARD_BACK, Z_BOARD_FRONT = 10.0, 11.6                         # a 10 mm module bay behind the board

# Mounting holes, M2. Rev 0 had the fourth at (52.5, 126.5) for its plug-in module; Rev 1 has none, so it returns
# to the corner, which also clears the right speaker (user, 2026-12-28).
HOLES = [(3.5, 3.5), (76.5, 3.5), (3.5, 126.5), (76.5, 126.5)]

# The 4.4" panel, portrait, its ribbon (FPC) on the right (Rev 0 README). Sharp LCP2111038A fig. 8-1: glass
# 94.8 x 75.2 x 1.64; the active and viewing areas sit 1.4 mm toward the edge away from the FPC (left here), so the
# glass sits 1.4 mm right of the board's centre and the picture is centred on the device (user, 2026-12-28).
PANEL = dict(x0=3.8, y0=10.0, x1=79.0, y1=104.8, t=1.64, gap=2.2)  # gap: board front to the panel's back
TOUCH_T = 1.0      # the 4-wire resistive layer on the glass, its tail round the bottom edge to J5 (to measure)
GASKET_T = 0.3     # foam between the touch layer and the case's front wall
VIEW = dict(cx=40.0, cy=57.4, w=68.4, h=90.8)              # viewing area (fig. 8-1)
ACTIVE = dict(cx=40.0, cy=57.4, w=67.2, h=89.6)

# Front buttons (Rev 0's places): four app keys and a d-pad over SW7/9/10/11. Switches: XKB TS-1088-AR02016, a JLCPCB
# basic part (user, 2026-12-31; Rev 0 keeps the 2.5 mm PTS810), 3.9 x 3.0 mm, 2.0 mm tall.
APP_KEYS = [(9.0, 110.0, "Date Book"), (21.0, 110.0, "Address"), (59.0, 110.0, "To Do"), (71.0, 110.0, "Memos")]
APP_KEY_D = 9.2
DPAD = dict(cx=40.0, cy=116.0, d=18.4, switches=[(40.0, 109.5), (40.0, 122.5), (32.0, 116.0), (48.0, 116.0)])
SWITCH_H = 2.0                                                   # TS-1088-AR02016 above the board
SWITCH_WL = (3.9, 3.0)                                           # its body
# The d-pad's top (user, 2026-12-28): round, a cross groove across it (a 1.5 mm rim left) and a dip in the middle
DPAD_TOP = dict(rim=1.5, groove_w=4.0, groove_depth=0.5, dip_d=6.0, dip_depth=0.8)

# Right side: vol +, vol -, power (user, 2026-12-25): B3U-3000P side-pressed switches on the back, plungers at
# the board edge. (y, key length)
SIDE_KEYS = [(46.0, 7.5, "vol +"), (54.0, 7.5, "vol -"), (66.0, 10.0, "power")]
SIDE_KEY_Z = Z_BOARD_BACK - 1.25                                 # B3U body 2.5 tall on the back: its plunger's middle
# Left side: the brightness thumbwheel, on the board (2026-12-28): Alps RK10J11R0A0H (LCSC C470766, catalogue p. 373),
# a 14 mm knob 1.0 thick, 2.5 above the board, mounted on the back with its terminals toward the board's middle. Its
# knob stands 1.0 out of the left side. Rev 0 had it at y 22 on a plug; at y 22 the knob would hit the module bay's
# wall, so Rev 1 has it at y 30. The housing (10.4 across) sits in a pocket in the wall's inside.
WHEEL = dict(cx=3.0, y=30.0, d=14.0, t=1.0, h=2.5, housing_d=10.4, z=Z_BOARD_BACK - 2.0)

# Top edge, front side (Rev 0): microSD card in from the top, the infrared window (IrDA + 38 kHz receiver + LED).
SD = dict(cx=14.2, w=12.5, z0=Z_BOARD_FRONT, z1=Z_BOARD_FRONT + 2.2)
IR_WINDOW = dict(cx=50.0, w=30.0, z0=Z_BOARD_FRONT, z1=Z_BOARD_FRONT + 4.4)
# In it (2026-12-28): the IrDA transceiver TFDU4101 side view (Rev 0's place, 9.7 x 4.7, 4.0 tall: data sheet
# 81288) and the 38 kHz receiver, Rev 1's TSOP75238TR side view (6.8 x 3.2, 3.0 tall; the TSOP38238 stands 8.3 mm,
# more than the 5.2 there). Lenses at the board's top edge.
IRDA = dict(cx=40.0, w=9.7, d=4.7, h=4.0)
IR_RX = dict(cx=60.0, w=6.8, d=3.2, h=3.0)

# Back: the cartridge slot (J9, Samtec HSEC8 on the slot board, mouth up at y 22) and the bay above it
# (Rev 0 place.py MODULE_BAY; docs/expansion.md): a flush cartridge about 60 x 21 mm, the case's lip over the bay's
# lower 10 mm (1.2 mm thick, 0.2 clearance), a click detent each side 5 mm above the cartridge shell's end.
SLOT_MOUTH_Y = 22.0
BAY = dict(x0=10.0, x1=70.0, y1=SLOT_MOUTH_Y)                    # open to the top edge; floor = the board's back
SOCKET = dict(w=24.6, l=12.05, h=5.2, board=1.0)                 # HSEC8-120 RA body on the 1.0 mm slot board
LIP = dict(h=10.0, t=1.2, clear=0.2)
SHELL_END_Y = SLOT_MOUTH_Y - 0.6                                 # plug 6.4 in, about 7 out of the shell
DETENT = dict(y=SHELL_END_Y - 5.0, len=2.0, depth=0.8)

# Back: battery BL-5C (53 x 34 x 5.5, Rev 0 place.py) under a door. The combined NFC + Qi coil (user, 2026-12-25;
# Rev 1's Qi coil TDK WR222230-26M8-G, 22 mm round, inside the NFC loop) is glued inside the door (user,
# 2026-12-28), so a battery swap leaves it in place: its four leads go to a small tab on a pedestal of the door with
# two 2-pin spring blocks (YZ188815093P-02025-03, LCSC C5200667: 2.5 pitch, 9.3 free, 7.0 working height, 6.5 the
# limit; through-hole), which press on gold pads on the board's back (J121 Qi, J7 NFC). The door's opening reaches
# 8.5 mm below the cell for them.
BATTERY = dict(x0=2.0, y0=40.0, x1=55.0, y1=74.0, t=5.5)
COIL = dict(x0=10.5, y0=42.0, x1=46.5, y1=72.0, t=1.0)          # on the door's inside: z from the back wall's inside
DOOR = dict(x0=2.0, y0=40.0, x1=55.0, y1=82.5)                   # the opening (plus 0.4 each side), seen from the front
CONTACT_PADS = [("J121", 18.75, 79.5), ("J7", 31.25, 79.5)]      # pad pairs' centres (2.5 pitch along x) on the back
# The spring block's drawing (2013-09-05): pins at 2.54, housing 5.30 x 2.50 x 1.50 on a 0.5 collar, 9.3 long with
# 0.8 tails, so 8.5 free above its board; 7.00 working height, 120 g per pin there (4.7 N on the door for four).
SPRING = dict(pitch=2.54, free=8.5, work=7.0, limit=6.5, block_w=5.3, block_d=2.5, block_h=2.0, tail=0.8, force_g=120)
TAB = dict(w=24.0, l=6.5, t=0.8, dy=-0.75, holes=10.5)           # hardware/coiltab: centred 0.75 above the pins' row,
#                                                                 # 1.2 mm holes at +-10.5 on the door's pins

# Bottom edge (user, 2026-12-25): USB-C centred, a speaker each side of it, the headphone jack 13 mm in from the
# case's left side (10 mm decided; 3 mm further in for the corner screw, user 2026-12-28).
# USB-C: HRO TYPE-C-31-M-12 on the back, its front 1.6 mm past the board's edge (1.4 mm inside the case's face), so
# a plug (6.65 mm of metal) goes fully in through a 1.0 mm recess for its moulding: a rule for Rev 1's layout.
USB = dict(cx=40.0, w=8.94, h=3.16, l=7.3, overhang=1.6, z=Z_BOARD_BACK - 3.16 / 2)
JACK = dict(cx=13.0 - CASE["margin"], d=5.0, w=6.0, l=14.5, h=5.0, z=Z_BOARD_BACK - 2.5)  # PJ-320D-4A on the back
# Speakers (2026-12-28): Xinghuaxin 2015BOXCF-2P1.25 (LCSC C49247025), 8 ohm 1 W, a 20 x 15 x 4.2 box whose sound
# openings are on one 20 mm side (drawing p. 5: check on a sample), 120 mm leads with a 1.25 mm plug (Rev 1's J102,
# J103: PicoBlade). Each lies with its 20 mm side along the bottom edge, held against the board's back (0.2 mm foam)
# by a tray, its openings into a short duct to the grille; grilles as the concept, 11-24 mm either side of the centre.
SPEAKERS = [dict(cx=40.0 - 16.5, y0=108.5, w=20.0, l=15.0, t=4.2), dict(cx=40.0 + 16.5, y0=108.5, w=20.0, l=15.0, t=4.2)]
GRILLE = dict(inner=11.0, outer=24.4, z=Z_BOARD_BACK - 0.2 - 4.2 / 2)   # the speakers' middle
# The microphone (user 2026-12-31: one, on the bottom edge, no earpiece): U104, a T3902 (3.5 x 2.65, bottom port) on
# the board's FRONT below the d-pad (10.6 mm from its centre, its cap 9.2), its port over a 0.5 mm hole through the
# board. On the back, between the USB-C and the right speaker's box, a short duct in the back shell (foam against the
# board round the hole) leads to a 1.0 mm pinhole in the case's bottom face at x = cx, 3.5 mm from the right grille:
# speakerphone needs the software's echo canceller.
MIC = dict(cx=47.5, cy=126.5, w=2.65, l=3.5, hole=0.5, pinhole=1.0)

# FM/AM radio (Rev 1): the AM ferrite loopstick on J120, away from the noisy parts: below the battery door, left,
# along x. Jiaxin SL4X30MW100T (AN383 Table 17, for portable radios): a 4 x 30 mm rod, about 6 across its winding.
# Held in two printed saddles from the back wall, 0.5 mm off the board.
LOOPSTICK = dict(x0=6.0, x1=36.0, cy=87.5, rod_d=4.0, d=6.0, z=Z_BOARD_BACK - 0.5 - 3.0)


def checks():
    """Compare with Rev 0's board file where Rev 1 keeps Rev 0's places."""
    import pathlib
    import re
    pcb = pathlib.Path(__file__).resolve().parent.parent / "rev0" / "rev0.kicad_pcb"
    s = pcb.read_text()
    at = {}
    for m in re.finditer(r'\n\t\(footprint "[^"]+"(.*?)\n\t\)', s, re.S):
        ref = re.search(r'\(property "Reference" "([^"]+)"', m.group(1)).group(1)
        a = re.search(r'\n\t\t\(at ([-\d.]+) ([-\d.]+)', m.group(1))
        at[ref] = (float(a.group(1)) - 100.0, float(a.group(2)) - 100.0)
    want = {"SW2": APP_KEYS[0][:2], "SW3": APP_KEYS[1][:2], "SW5": APP_KEYS[2][:2], "SW6": APP_KEYS[3][:2],
            "SW7": DPAD["switches"][0], "SW9": DPAD["switches"][1], "SW10": DPAD["switches"][2],
            "SW11": DPAD["switches"][3], "J6": (SD["cx"], None), "J9": (40.0, SLOT_MOUTH_Y), "U15": (IRDA["cx"], None),
            "SW4": (None, SIDE_KEYS[0][0]), "SW8": (None, SIDE_KEYS[1][0]), "SW1": (None, SIDE_KEYS[2][0]),
            "H1": HOLES[0], "H2": HOLES[1], "H3": HOLES[2]}
    bad = 0
    for ref, (x, y) in want.items():
        rx, ry = at[ref]
        ok = (x is None or abs(rx - x) < 0.05) and (y is None or abs(ry - y) < 0.05)
        bad += not ok
        print(f"  {ref:5s} Rev 0 ({rx:6.2f}, {ry:6.2f})  Rev 1 ({x if x is not None else '-'}, "
              f"{y if y is not None else '-'})  {'same' if ok else 'DIFFERENT'}")
    print(f"  H4    Rev 0 {at['H4']}  Rev 1 {HOLES[3]}  moved (no module on Rev 1)")
    print(f"  J11   Rev 0 {at['J11']}  Rev 1 wheel at y {WHEEL['y']}: on the board, moved clear of the bay")
    print(f"  U14   Rev 0 {at['U14']}  Rev 1 receiver at x {IR_RX['cx']}: the SMD side-view part, inside the window")
    bad += mic_check()
    return bad


def mic_check():
    """The microphone's hole and duct clear of the USB-C, the right speaker and the board's edge; the part (on the
    front) clear of the d-pad's cap."""
    x0, x1 = MIC["cx"] - MIC["w"] / 2, MIC["cx"] + MIC["w"] / 2
    y0, y1 = MIC["cy"] - MIC["l"] / 2, MIC["cy"] + MIC["l"] / 2
    usb_x1 = USB["cx"] + USB["w"] / 2
    spk = SPEAKERS[1]
    spk_y1 = spk["y0"] + spk["l"]
    gaps = {"USB-C": x0 - usb_x1, "right speaker (below its box)": y0 - spk_y1,
            "board edge": BOARD["h"] - y1,
            "d-pad's cap (front)": ((MIC["cx"] - DPAD["cx"]) ** 2 + (y0 - DPAD["cy"]) ** 2) ** 0.5 - DPAD["d"] / 2}
    bad = 0
    for what, g in gaps.items():
        ok = g >= 0.5
        bad += not ok
        print(f"  MIC   {g:5.2f} mm from the {what}  {'ok' if ok else 'TOO CLOSE'}")
    grille = MIC["cx"] - (40.0 + GRILLE["inner"])
    print(f"  MIC   {abs(grille):5.2f} mm from the right grille's inner edge (echo: the software cancels it)")
    return bad


if __name__ == "__main__":
    import sys
    print("Rev 1 mechanical layout against Rev 0's board:")
    sys.exit(1 if checks() else 0)
