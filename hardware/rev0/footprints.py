#!/usr/bin/env python3
"""Rev 0's own footprints (almanac.pretty): the parts KiCad's libraries don't have, each from its maker's
recommended land pattern (the source is in each footprint's descr). Run it again after a change; check the result
with `kicad-cli fp upgrade` and look at `kicad-cli fp export svg`.

  python3 hardware/rev0/footprints.py
"""
import pathlib

OUT = pathlib.Path(__file__).resolve().parent / "almanac.pretty"


def f(v):
    s = f"{v:.4f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def text(kind, value, at, layer, hide=False):
    return (f'\t(property "{kind}" "{value}" (at {f(at[0])} {f(at[1])} 0) (layer "{layer}")'
            f'{" (hide yes)" if hide else ""} (effects (font (size 0.8 0.8) (thickness 0.12))))')


def rect(x0, y0, x1, y1, layer, width):
    return (f'\t(fp_rect (start {f(x0)} {f(y0)}) (end {f(x1)} {f(y1)}) (stroke (width {f(width)}) (type solid))'
            f' (fill no) (layer "{layer}"))')


def line(a, b, layer, width):
    return (f'\t(fp_line (start {f(a[0])} {f(a[1])}) (end {f(b[0])} {f(b[1])}) (stroke (width {f(width)})'
            f' (type solid)) (layer "{layer}"))')


def circle(c, r, layer, width, fill=False):
    return (f'\t(fp_circle (center {f(c[0])} {f(c[1])}) (end {f(c[0] + r)} {f(c[1])}) (stroke (width {f(width)})'
            f' (type solid)) (fill {"yes" if fill else "no"}) (layer "{layer}"))')


def pad(num, x, y, w, h, layers=("F.Cu", "F.Paste", "F.Mask"), shape="roundrect"):
    ls = " ".join(f'"{x}"' for x in layers)
    rr = " (roundrect_rratio 0.25)" if shape == "roundrect" else ""
    return f'\t(pad "{num}" smd {shape} (at {f(x)} {f(y)}) (size {f(w)} {f(h)}) (layers {ls}){rr})'


def footprint(name, descr, tags, body, court, pads, extra=(), attr="smd"):
    """body / court: (x0, y0, x1, y1) of the part's outline and its courtyard."""
    bx0, by0, bx1, by1 = body
    cx0, cy0, cx1, cy1 = court or body  # None: no courtyard (a footprint that is a board's own edge)
    items = [
        f'(footprint "{name}"', '\t(version 20260206)', '\t(generator "almanac_footprints")', '\t(layer "F.Cu")',
        f'\t(descr "{descr}")', f'\t(tags "{tags}")',
        text("Reference", "REF**", (0, cy0 - 0.8), "F.SilkS"),
        text("Value", name, (0, cy1 + 0.8), "F.Fab"),
        text("Datasheet", "", (0, 0), "F.Fab", hide=True),
        text("Description", descr, (0, 0), "F.Fab", hide=True),
        f'\t(attr {attr})',
        rect(bx0, by0, bx1, by1, "F.Fab", 0.1),
        *([rect(cx0, cy0, cx1, cy1, "F.CrtYd", 0.05)] if court else []),
        f'\t(fp_text user "${{REFERENCE}}" (at 0 {f((by0 + by1) / 2)} 0) (layer "F.Fab")'
        ' (effects (font (size 0.5 0.5) (thickness 0.08))))',
        *extra, *pads, ')']
    (OUT / f"{name}.kicad_mod").write_text("\n".join(items) + "\n")


def rv3032_c7():
    # Micro Crystal RV-3032-C7 Application Manual rev 1.3, 9.1: pads 0.5 x 0.8 at 0.9 pitch, rows 0.4 apart
    # (2.0 overall); top view (2.1): pins 1-4 left to right on the bottom row, 8-5 on the top row.
    xs = (-1.35, -0.45, 0.45, 1.35)
    pads = [pad(str(i + 1), x, 0.6, 0.5, 0.8) for i, x in enumerate(xs)]
    pads += [pad(str(8 - i), x, -0.6, 0.5, 0.8) for i, x in enumerate(xs)]
    extra = [circle((-1.35, 1.45), 0.12, "F.SilkS", 0.12, fill=True),  # pin 1
             line((-1.0, -0.75), (-0.8, -0.75), "F.SilkS", 0.12)]
    footprint("RV-3032-C7", "Micro Crystal RV-3032-C7 RTC, C7 package 3.2x1.5 mm; land pattern from the "
              "Application Manual rev 1.3 section 9.1", "RTC RV-3032 C7",
              (-1.6, -0.75, 1.6, 0.75), (-1.85, -1.25, 1.85, 1.25), pads, extra)


def tps63802_dla():
    # TI SLVSEU9D, DLA0010A example board layout: 1-5 left column 0.6 x 0.25 at x -0.9; 10, 9, 7, 6 right
    # column 0.9 x 0.25 at x 0.75; pin 8 (GND) the long middle pad 1.3 x 0.25 at x 0.55; 0.5 pitch.
    ys = (-1.0, -0.5, 0.0, 0.5, 1.0)
    pads = [pad(str(i + 1), -0.9, y, 0.6, 0.25) for i, y in enumerate(ys)]
    for num, y in (("10", -1.0), ("9", -0.5), ("7", 0.5), ("6", 1.0)):
        pads.append(pad(num, 0.75, y, 0.9, 0.25))
    pads.append(pad("8", 0.55, 0.0, 1.3, 0.25))
    extra = [circle((-1.45, -1.55), 0.12, "F.SilkS", 0.12, fill=True)]
    footprint("Texas_DLA0010A_VSON-HR-10_2x3mm_P0.5mm", "TI VSON-HR 10, 2x3 mm (DLA0010A), TPS63802DLA; land "
              "pattern from SLVSEU9D's example board layout", "VSON-HR TPS63802 DLA",
              (-1.0, -1.5, 1.0, 1.5), (-1.45, -1.75, 1.45, 1.75), pads, extra)


def tfdu4101_side():
    # Vishay TFDU4101 rev 2.5, Fig. 4 (side view): 8 pads 0.6 wide at 1.0 pitch, 2.5 long, 0.3 past the
    # package's back; solder paste only on a 0.5 strip starting 0.6 from the pads' outer end. Lenses toward +y:
    # put that side at the board's edge.
    pads = []
    for i in range(8):
        x = -3.5 + i
        pads.append(pad(str(i + 1), x, 0.95, 0.6, 2.5, layers=("F.Cu", "F.Mask"), shape="rect"))
        pads.append(pad("", x, 0.55, 0.6, 0.5, layers=("F.Paste",), shape="rect"))
    extra = [line((-4.95, 4.7), (4.95, 4.7), "F.Fab", 0.1),
             f'\t(fp_text user "lens side: board edge" (at 0 3.6 0) (layer "F.Fab")'
             ' (effects (font (size 0.5 0.5) (thickness 0.08))))',
             circle((-4.3, -0.6), 0.12, "F.SilkS", 0.12, fill=True)]
    footprint("Vishay_TFDU4101_SideView", "Vishay TFDU4101 IrDA transceiver, side view (beam along the board); land "
              "pattern and paste from the data sheet rev 2.5 Fig. 4", "IrDA TFDU4101 Vishay",
              (-4.95, 0.0, 4.95, 4.7), (-5.2, -0.55, 5.2, 4.95), pads, extra)


def cph3225a():
    # Seiko Instruments MicroBattery catalogue (rev05, page 21): body 3.2 x 2.5, two 1 x 1 terminals at the ends,
    # + on the left (the dot's side). Pads 1.2 x 1.2, 0.1 past each end for the fillet. Pad 1 = +.
    pads = [pad("1", -1.2, 0, 1.2, 1.2), pad("2", 1.2, 0, 1.2, 1.2)]
    extra = [f'\t(fp_text user "+" (at -2.4 0 0) (layer "F.SilkS") (effects (font (size 0.8 0.8) (thickness 0.12))))']
    footprint("Seiko_CPH3225A", "Seiko CPH3225A / CPM3225A chip EDLC, 3.2x2.5 mm; from the MicroBattery catalogue "
              "rev05 page 21 (check the + mark on the parts at assembly)", "EDLC supercapacitor Seiko CPH3225A",
              (-1.6, -1.25, 1.6, 1.25), (-2.05, -1.5, 2.05, 1.5), pads, extra)


def hsec8_120_ra():
    # Samtec HSEC8-120-01-x-RA, right-angle card-edge socket, 20 a row at 0.8 mm, 1.6 mm card. Land pattern from
    # Samtec's "Recommended PCB layout for HSEC8-1XX-XX-X-RA-XX-XX" rev AA (2022-11-23), Fig. 1 and Detail A,
    # Table 1 row "20": D 15.20 (pad span), C 3.10, E 19.50, F 21.40, A 24.60 (outline), B 0.95.
    # y = distance from the board edge the mouth sits at (y 0; the body overhangs it by 0.30), body toward +y.
    # Even pins: the row away from the edge, pads 0.50 x 1.65 from y 9.10 to 10.75; odd pins: the row toward the
    # edge, 0.50 x 1.35 from y 7.25 to 8.60; the same columns. Two 1.40 NPTH locating holes at y 9.00, x +-10.70;
    # two 0.81 PTH solder tabs (paste in hole, Samtec's stencil sheet: 0.15 mm stencil) at y 2.00, x +-9.75.
    # Seen from the top, Samtec draws the edge at the bottom with pin 1 left: here the edge is at the top, so
    # pin 1 is on the right (+x).
    pads = []
    for k in range(20):
        x = 7.6 - 0.8 * k
        pads.append(pad(str(2 * k + 1), x, 7.925, 0.50, 1.35, shape="rect"))
        pads.append(pad(str(2 * k + 2), x, 9.925, 0.50, 1.65, shape="rect"))
    for x in (-10.70, 10.70):
        pads.append(f'\t(pad "" np_thru_hole circle (at {f(x)} 9) (size 1.4 1.4) (drill 1.4) (layers "*.Cu" "*.Mask"))')
    for x in (-9.75, 9.75):
        pads.append(f'\t(pad "MP" thru_hole circle (at {f(x)} 2) (size 1.3 1.3) (drill 0.81) (layers "*.Cu" "*.Mask" "F.Paste"))')
    extra = [line((-12.3, 0), (12.3, 0), "Dwgs.User", 0.1),
             f'\t(fp_text user "board edge here: mouth" (at 0 1.0 0) (layer "F.Fab")'
             ' (effects (font (size 0.7 0.7) (thickness 0.1))))',
             circle((7.6, 6.6), 0.15, "F.SilkS", 0.12, fill=True)]  # pin 1
    footprint("Samtec_HSEC8-120-01-x-RA", "Samtec HSEC8-120-01-L-RA / -S-RA right-angle card-edge socket, 2x20, "
              "0.8 mm, 1.6 mm card; land pattern from Samtec's recommended PCB layout HSEC8-1XX-XX-X-RA-XX-XX rev AA",
              "Samtec HSEC8 card edge right angle cartridge",
              (-12.3, -0.3, 12.3, 11.75), (-12.55, -0.55, 12.55, 12.0), pads, extra, attr="smd")


# ---- The slot board (user, 2026-12-25): the HSEC8 socket on a 1.0 mm board of its own, 30 x 15 mm, soldered to the
# main board by 40 castellated pads (half holes) along its three closed edges. It lifts the cartridge 1 mm, so a
# module has about 2.6 mm for parts on its inner face. Same frame as hsec8_120_ra(): the mouth edge at y 0, x
# centred, the board toward +y. Pins 1-9 on the +x side (front to back), 10-31 along the back edge (+x to -x),
# 32-40 on the -x side (back to front): each socket pin's own pad, so the boards' netlists match pin for pin.
SLOT_W, SLOT_D, SLOT_PITCH = 30.0, 15.0, 1.27


def slot_positions():
    """(pin, x, y, side) of each castellation's centre, on the slot board's edge."""
    out = []
    for j in range(9):
        out.append((str(1 + j), SLOT_W / 2, 3.0 + SLOT_PITCH * j, "R"))
    for k in range(22):
        out.append((str(10 + k), SLOT_PITCH * (10.5 - k), SLOT_D, "B"))
    for j in range(9):
        out.append((str(32 + j), -SLOT_W / 2, 3.0 + SLOT_PITCH * (8 - j), "L"))
    return out


def _edge_pad(num, x, y, side, along, across, out=0.0, kind="smd", drill=None):
    dx, dy = {"R": (1, 0), "L": (-1, 0), "B": (0, 1)}[side]
    w, h = (across, along) if side in "RL" else (along, across)
    x, y = x + dx * out, y + dy * out
    if kind == "smd":
        return pad(num, x, y, w, h)
    return (f'\t(pad "{num}" thru_hole roundrect (at {f(x)} {f(y)}) (size {f(w)} {f(h)}) (drill {f(drill)})'
            f' (property pad_prop_castellated) (layers "*.Cu" "*.Mask") (roundrect_rratio 0.25))')


def slot_board_castellated_40():
    # No courtyard: this footprint is the slot board's own edge, with the socket inside it.
    # On the slot board: 0.6 mm plated holes cut in half by the board edge (JLCPCB's castellated holes: hole >= 0.5,
    # hole to hole >= 0.5 at this 1.27 pitch). The board edge itself is drawn in the slot board's own .kicad_pcb.
    pads = [_edge_pad(n, x, y, sd, 0.85, 1.6, kind="pth", drill=0.6) for n, x, y, sd in slot_positions()]
    footprint("SlotBoard_Castellated_40", "Almanac slot board edge: 40 castellated pads, 1.27 mm, around a 30 x 15 "
              "mm board (hardware/slot)", "Almanac castellated slot board",
              (-SLOT_W / 2, 0, SLOT_W / 2, SLOT_D), None, pads, attr="through_hole")


def slot_board_land_40():
    # On the main board: the slot board's land pattern, pads 0.85 x 1.8 reaching 0.8 mm under its edge and 1.0 mm
    # out for the solder fillet; clearance holes for what comes through the slot board's underside: the socket's
    # locating posts (1.40 mm, about 1.5 mm below its seat: Samtec's drawing) and its two soldered tabs.
    pads = [_edge_pad(n, x, y, sd, 0.85, 1.8, out=0.1) for n, x, y, sd in slot_positions()]
    for x in (-10.70, 10.70):
        pads.append(f'\t(pad "" np_thru_hole circle (at {f(x)} 9) (size 1.9 1.9) (drill 1.9) (layers "*.Cu" "*.Mask"))')
    for x in (-9.75, 9.75):
        pads.append(f'\t(pad "" np_thru_hole circle (at {f(x)} 2) (size 1.6 1.6) (drill 1.6) (layers "*.Cu" "*.Mask"))')
    # the outline 0.3 mm outside the pads (which reach 1.0 mm past the slot board's edge), not on them
    extra = [rect(-SLOT_W / 2 - 1.3, 0, SLOT_W / 2 + 1.3, SLOT_D + 1.3, "F.SilkS", 0.12),
             line((-12.3, -0.3), (12.3, -0.3), "Dwgs.User", 0.1),
             f'\t(fp_text user "slot board here; cartridge mouth this edge" (at 0 1.2 0) (layer "F.Fab")'
             ' (effects (font (size 0.7 0.7) (thickness 0.1))))',
             circle((SLOT_W / 2 - 1.6, 1.6), 0.25, "F.SilkS", 0.12, fill=True)]  # pin 1's side
    footprint("SlotBoard_Land_40", "Land pattern for the Almanac slot board (hardware/slot): 40 pads at 1.27 mm "
              "around 30 x 15 mm, soldered to its castellations; holes for the HSEC8 socket's posts and tabs",
              "Almanac slot board land castellated",
              (-SLOT_W / 2, -0.3, SLOT_W / 2, SLOT_D), (-SLOT_W / 2 - 1.3, -0.55, SLOT_W / 2 + 1.3, SLOT_D + 1.3),
              pads, extra)


def texas_dsbga6_yff():
    # Rev 1's TPS610997 (the fixed 5.0 V display boost), made only in TI's YFF0006 DSBGA: 2 x 3 balls at 0.4 mm,
    # body 0.88 x 1.23 mm. Land pattern from the data sheet (SLVSD88M, YFF0006 land pattern example): 0.23 mm
    # round non-solder-mask-defined pads; paste 0.25 mm squares, rounded (stencil example, 0.1 mm stencil).
    pads = []
    for ci, col in enumerate("12"):
        for ri, row in enumerate("ABC"):
            x, y = (ci - 0.5) * 0.4, (ri - 1) * 0.4
            pads.append(f'\t(pad "{row}{col}" smd circle (at {f(x)} {f(y)}) (size 0.23 0.23) (layers "F.Cu" "F.Mask")'
                        f' (solder_mask_margin 0.05))')
            pads.append(f'\t(pad "{row}{col}" smd roundrect (at {f(x)} {f(y)}) (size 0.25 0.25) (layers "F.Paste")'
                        f' (roundrect_rratio 0.2))')
    extra = [circle((-0.62, -0.75), 0.06, "F.SilkS", 0.12, fill=True),  # ball A1's corner
             line((-0.55, -0.72), (-0.55, 0.72), "F.SilkS", 0.1), line((0.55, -0.72), (0.55, 0.72), "F.SilkS", 0.1)]
    footprint("Texas_DSBGA-6_YFF_0.88x1.23mm_P0.4mm", "TI YFF0006 DSBGA, 6 balls 2 x 3 at 0.4 mm, 0.88 x 1.23 mm "
              "(TPS610997; SLVSD88M land pattern example)", "DSBGA WCSP YFF TPS610997",
              (-0.44, -0.615, 0.44, 0.615), (-0.7, -0.87, 0.7, 0.87), pads, extra)


# --- Rev 1's (2026-12-28; hardware/rev1/mech.py). Drawings read from the makers' PDFs: check each against its
# data sheet again before Rev 1's layout.
def tsop75_side():
    # Vishay TSOP752.. / TSOP754.. (doc 82494 rev 2.2), "proposed pad layout from component side": 4 pads 0.8 x 1.8
    # at 1.27, in the order GND, VS, OUT, GND. Mounted side view (taping TR), its lens toward +y: that side at the
    # board's edge, 3.0 mm tall. Pads numbered for KiCad's 3-pin TSOP382xx symbol (1 OUT, 2 GND, 3 VS): both GND
    # pads are "2".
    pads = [pad(n, -1.905 + i * 1.27, 0, 0.8, 1.8) for i, n in enumerate(("2", "3", "1", "2"))]
    extra = [line((-3.4, 3.2), (3.4, 3.2), "F.Fab", 0.1),
             f'\t(fp_text user "lens side: board edge" (at 0 2.4 0) (layer "F.Fab")'
             ' (effects (font (size 0.5 0.5) (thickness 0.08))))',
             circle((-2.75, -1.2), 0.12, "F.SilkS", 0.12, fill=True)]
    footprint("Vishay_TSOP75_SideView", "Vishay TSOP752xx/TSOP754xx 38 kHz IR receiver, SMD, side view (taping TR); "
              "pads from doc 82494 rev 2.2 p. 7, numbered for the TSOP382xx symbol (1 OUT, 2 GND, 3 VS)",
              "IR receiver TSOP75238 Vishay side view", (-3.4, -0.9, 3.4, 3.2), (-3.65, -1.15, 3.65, 4.6), pads, extra)


def alps_rk10j_reflow():
    # Alps Alpine RK10J1..R (reflow), catalogue p. 373, land pattern seen from the component side, origin at the
    # knob's centre: two fixing pads 2.2 x 1.4 with 10 between them, their lower edge 1.0 above the centre; five
    # terminals 1.2 x 1.4 at 2.0 pitch, their top edge 8.3 below the centre, in the order 1, 2, dummy, dummy, 3
    # (pin layout, "10 type single, reflow"). 2 is the wiper. Knob 14 across, 1.0 thick, 2.5 above the board.
    pads = [pad("", -6.1, -1.7, 2.2, 1.4), pad("", 6.1, -1.7, 2.2, 1.4)]
    pads += [pad(n, -4.0 + i * 2.0, 9.0, 1.2, 1.4) for i, n in enumerate(("1", "2", "", "", "3"))]
    extra = [circle((0, 0), 7.0, "F.Fab", 0.1), circle((-4.0, 10.3), 0.15, "F.SilkS", 0.15, fill=True)]
    footprint("Alps_RK10J_Reflow", "Alps Alpine RK10J1..R thumbwheel potentiometer, 14 mm knob, reflow; land pattern "
              "from the catalogue (p. 373)", "potentiometer thumbwheel RK10J Alps",
              (-7.0, -7.0, 7.0, 9.7), (-7.35, -7.35, 7.35, 10.0), pads, extra)


def contact_pads_2():
    # Two gold pads for spring contacts (the battery door's coil tab presses its pins on them; hardware/coiltab):
    # 2.0 x 2.6 at the springs' 2.54 pitch (0.54 between them), no paste, so nothing is fitted. ENIG finish. A
    # plunger tip (0.9 across) may land 0.55 off centre along the row and 0.85 across it.
    pads = [pad(n, (i - 0.5) * 2.54, 0, 2.0, 2.6, layers=("F.Cu", "F.Mask"), shape="rect") for i, n in enumerate("12")]
    footprint("ContactPads_1x02_P2.54mm", "Two 2.0 x 2.6 mm gold pads at 2.54 mm for spring contacts (no part fitted)",
              "contact pad pogo spring", (-2.27, -1.3, 2.27, 1.3), (-2.52, -1.55, 2.52, 1.55), pads, attr="smd")


def tht_pad(num, x, y, d, drill):
    return (f'\t(pad "{num}" thru_hole {"rect" if num == "1" else "circle"} (at {f(x)} {f(y)}) (size {f(d)} {f(d)})'
            f' (drill {f(drill)}) (layers "*.Cu" "*.Mask"))')


def xyz_pogo_2p():
    # Shenzhen Xin Yang Ze YZ188815093P-02025-03 (LCSC C5200667), drawing 2013-09-05: two spring pins at 2.54 in a
    # 5.30 x 2.50 x 1.50 housing on a 0.5 collar, tails 0.9 x 0.8 through the board; recommended holes 1.10 in
    # 2.20 pads. 9.3 long, working height 7.00 above the board, 120 g per pin there.
    pads = [tht_pad(n, (i - 0.5) * 2.54, 0, 2.2, 1.1) for i, n in enumerate("12")]
    footprint("XYZ_YZ188815093P-02025_2P_P2.54mm", "Spring-pin block, 2 pins at 2.54 mm, through-hole, 7.0 mm "
              "working height (Xin Yang Ze YZ188815093P-02025-03 drawing)", "pogo spring pin contact 2.54",
              (-2.65, -1.25, 2.65, 1.25), (-2.9, -1.5, 2.9, 1.5), pads, attr="through_hole")


def coiltab_lead_pads():
    # The coil tab's four solder pads for the coil's leads (hardware/coiltab): 1.4 x 1.8 above each spring pin,
    # Qi's pair on the left, NFC's on the right (pins 1-4 as the springs' order, left to right).
    xs = (-7.52, -4.98, 4.98, 7.52)
    pads = [pad(str(i + 1), x, 0, 1.4, 1.8, layers=("F.Cu", "F.Mask")) for i, x in enumerate(xs)]
    footprint("CoilTab_LeadPads", "Four 1.4 x 1.8 mm pads for the coil's leads on the coil tab (soldered by hand)",
              "solder pad wire coil", (-8.22, -0.9, 8.22, 0.9), (-8.47, -1.15, 8.47, 1.15), pads, attr="smd")


if __name__ == "__main__":
    OUT.mkdir(exist_ok=True)
    for fn in (rv3032_c7, tps63802_dla, tfdu4101_side, cph3225a, hsec8_120_ra, slot_board_castellated_40,
               slot_board_land_40, texas_dsbga6_yff, tsop75_side, alps_rk10j_reflow, contact_pads_2,
               xyz_pogo_2p, coiltab_lead_pads):
        fn()
    print("wrote", ", ".join(sorted(p.name for p in OUT.glob("*.kicad_mod"))))
