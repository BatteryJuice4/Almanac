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
    cx0, cy0, cx1, cy1 = court
    items = [
        f'(footprint "{name}"', '\t(version 20260206)', '\t(generator "almanac_footprints")', '\t(layer "F.Cu")',
        f'\t(descr "{descr}")', f'\t(tags "{tags}")',
        text("Reference", "REF**", (0, cy0 - 0.8), "F.SilkS"),
        text("Value", name, (0, cy1 + 0.8), "F.Fab"),
        text("Datasheet", "", (0, 0), "F.Fab", hide=True),
        text("Description", descr, (0, 0), "F.Fab", hide=True),
        f'\t(attr {attr})',
        rect(bx0, by0, bx1, by1, "F.Fab", 0.1),
        rect(cx0, cy0, cx1, cy1, "F.CrtYd", 0.05),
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


if __name__ == "__main__":
    OUT.mkdir(exist_ok=True)
    for fn in (rv3032_c7, tps63802_dla, tfdu4101_side, cph3225a, hsec8_120_ra):
        fn()
    print("wrote", ", ".join(sorted(p.name for p in OUT.glob("*.kicad_mod"))))
