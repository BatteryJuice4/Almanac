#!/usr/bin/env python3
"""Rev 1: make rev1.kicad_pcb from the schematic and place the parts (first draft for review, 2026-12-28).

Run once: `python3 place.py` (KiCad 10's pcbnew). It reads the schematic's netlist through kicad-cli, loads every
footprint, gives each pad its net, draws the outline, holes and keep-outs from mech.py and places the parts: every
part the case touches at its mech.py place, the chips at the places below, the small parts near the chips they
connect to. Once the board has been changed in KiCad by hand, the .kicad_pcb is the source: this refuses to run
over it without --force.

The processor block is not drawn (the chip is not chosen: README.md, step 2), so an area is kept for it: PROC on
the front, with the radio's antenna keep-out on all four layers at the right edge (Rev 0's place). Nothing is
routed yet: the processor's pins decide most of the routes.

Coordinates: millimetres from the board's top-left corner seen from the FRONT (the screen side, KiCad's F side).
F: the parts under the panel (all under 2 mm: the panel sits 2.2 mm above the board), the buttons below it, the
card socket and infrared parts at the top edge. B: the parts the case holds on the back (USB-C, jack, side keys,
wheel, cartridge land, contact pads, plugs), the sound and radio blocks below the battery door, test points.
"""
import os
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mech as M  # noqa: E402

PCB = os.path.join(HERE, "rev1.kicad_pcb")
STOCK = "/usr/share/kicad/footprints"
LIB = os.path.join(HERE, "..", "rev0", "almanac.pretty")

W, H = 80.0, 130.0
CORNER = 3.0
OX, OY = 100.0, 100.0
P = M.PANEL
PANEL = (P["x0"], P["y0"], P["x1"], P["y1"])

# Kept for the processor block (chip, flash, PSRAM, crystal, core regulator, radio): front, under the panel
PROC = (48.0, 60.0, 78.0, 98.0)
# The radio's antenna at the right edge (Rev 0's place): no copper on any layer, no parts on either face
ANTENNA = (56.0, 70.0, 80.0, 87.0)

# Where nothing may go on the back (seen from the front): the battery door's opening, the cartridge bay, the
# speakers and their trays, the loopstick (0.5 mm off the board), the coil tab under the door
D = M.DOOR
BACK_KEEP = [
    (D["x0"], D["y0"], D["x1"], D["y1"]),
    (M.BAY["x0"], 0.0, M.BAY["x1"], M.BAY["y1"] - 16.6),                 # the bay above the slot board
    *[(s["cx"] - s["w"] / 2 - 0.5, s["y0"] - 0.5, s["cx"] + s["w"] / 2 + 0.5, s["y0"] + s["l"] + 0.5)
      for s in M.SPEAKERS],
    (M.LOOPSTICK["x0"] - 0.5, M.LOOPSTICK["cy"] - M.LOOPSTICK["d"] / 2 - 0.5,
     M.LOOPSTICK["x1"] + 0.5, M.LOOPSTICK["cy"] + M.LOOPSTICK["d"] / 2 + 0.5),
    ANTENNA,
]
HOLE_KEEP = 2.8                                                      # 5.6 mm round each hole, both faces (screw posts)

# Parts the case touches: ref -> (x, y, rotation, side). None = worked out by fix_edge() below.
J3_X = 69.0 + (P["x1"] - 77.6)                                       # the FPC's place on the glass, as Rev 0
FIXED = {
    # top edge, front: card socket, IrDA, remote receiver (side view, lens at the edge) and LED
    "J6": (M.SD["cx"], 9.2, 180, "F"),
    "U15": (M.IRDA["cx"], 4.7, 180, "F"),
    "D21": (52.0, 1.7, 0, "F"),
    "U14": (M.IR_RX["cx"], 3.3, 180, "F"),
    # the panel's FPC on its right edge, the touch tail round the bottom edge
    "J3": (J3_X, 56.4, 90, "F"),
    "J5": (40.0, 99.0, 0, "F"),
    # front keys (mech.py)
    "SW2": (*M.APP_KEYS[0][:2], 0, "F"), "SW3": (*M.APP_KEYS[1][:2], 0, "F"),
    "SW5": (*M.APP_KEYS[2][:2], 0, "F"), "SW6": (*M.APP_KEYS[3][:2], 0, "F"),
    "SW7": (*M.DPAD["switches"][0], 0, "F"), "SW9": (*M.DPAD["switches"][1], 0, "F"),
    "SW10": (*M.DPAD["switches"][2], 0, "F"), "SW11": (*M.DPAD["switches"][3], 0, "F"),
    # right side keys on the back, plungers at the edge (as Rev 0)
    "SW4": (77.6, M.SIDE_KEYS[0][0], 90, "B"), "SW8": (77.6, M.SIDE_KEYS[1][0], 90, "B"),
    "SW1": (77.6, M.SIDE_KEYS[2][0], 90, "B"),
    # the cartridge's land for the slot board, top of the back
    "J9": (40.0, M.SLOT_MOUTH_Y, 180, "B"),
    # inside the battery door: the battery plug, the coil's contact pads (pad 1 left seen from the front)
    "J1": (8.0, 80.5, 180, "B"),
    "J121": (M.CONTACT_PADS[0][1], M.CONTACT_PADS[0][2], None, "B"),
    "J7": (M.CONTACT_PADS[1][1], M.CONTACT_PADS[1][2], None, "B"),
    # bottom edge, back: USB-C centred (front 1.6 past the edge), the jack (nose 1.3 past), speaker plugs
    "J100": (M.USB["cx"], None, None, "B"),
    "J101": (M.JACK["cx"], None, None, "B"),
    "J102": (M.SPEAKERS[0]["cx"], M.SPEAKERS[0]["y0"] - 4.0, None, "B"),   # mouths down, to the speakers
    "J103": (M.SPEAKERS[1]["cx"], M.SPEAKERS[1]["y0"] - 4.0, None, "B"),
    # left side: the brightness wheel on the back, its knob 1.0 out of the case, terminals inward
    "RV1": (M.WHEEL["cx"], M.WHEEL["y"], None, "B"),
    # back: loopstick plug by the rod's end, the meter link, front light and motor plugs, the buzzer
    "J120": (M.LOOPSTICK["x1"] + 4.0, M.LOOPSTICK["cy"], 90, "B"),
    "J2": (45.5, 87.5, 0, "B"),
    "J4": (72.0, 30.0, 270, "B"),
    "J8": (60.0, 91.5, 0, "B"),
    "D100": (M.USB["cx"], 117.0, 0, "B"),                            # USB ESD, by the connector
    "U104": (M.MIC["cx"], M.MIC["cy"], 0, "F"),                      # the microphone (2026-12-31), port to the back
}
# The bring-up row (gen.py TEST_ROW, TP20-TP30; user, 2026-12-30): one line of 11 pads at 2.54 mm on the back by
# the right edge, below the antenna's keep-out and beside the right speaker, pad 1 (GND) at the top, for a pogo-pin
# jig on the bare board
TEST_ROW_AT = (74.5, 96.0)
FIXED.update({f"TP{20 + i}": (TEST_ROW_AT[0], TEST_ROW_AT[1] + 2.54 * i, 0, "B") for i in range(11)})


def row_label(fp):
    """A bring-up row pad: its net's name on the silkscreen beside it, in place of its reference."""
    if fp.GetReference() not in FIXED or not fp.GetReference().startswith("TP"):
        return
    x, y = at_mm(fp.GetPosition())
    fp.Reference().SetVisible(False)
    name = fp.GetValue().lstrip("+").replace("I2C_", "").replace("DEBUG_", "DBG_")
    t = pcbnew.PCB_TEXT(fp)                                    # the footprint's own text: the value stays the net's
    t.SetText(name); t.SetLayer(pcbnew.B_SilkS); t.SetMirrored(True)
    t.SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8))); t.SetTextThickness(mm(0.15))
    t.SetHorizJustify(pcbnew.GR_TEXT_H_ALIGN_LEFT)              # mirrored on the back: reads leftwards from the pad
    t.SetPosition(pt(x - 1.4, y))
    fp.Add(t)

FIDUCIALS = [(2.0, 9.0, "F"), (77.5, 8.5, "F"), (2.0, 118.0, "F"),
             (2.0, 14.0, "B"), (78.0, 106.0, "B"), (30.0, 127.5, "B")]

# Chips: ref -> (x, y, rotation, side)
CHIPS = {
    "U10": (26.0, 12.0, 0, "F"),     # card power
    "U13": (68.0, 12.0, 0, "F"),     # infrared power
    "U7": (66.0, 22.0, 0, "F"),      # clock
    "U16": (40.0, 32.0, 0, "F"),     # cartridge power
    "U17": (26.0, 38.0, 0, "F"), "U18": (52.0, 38.0, 0, "F"),   # cartridge buffers
    "U5": (64.0, 38.0, 0, "F"),      # 5 V boost for the panel
    "U6": (63.0, 50.0, 0, "F"),      # front light
    "U130": (14.0, 70.0, 0, "F"),    # Qi, by J121
    "U11": (37.0, 70.0, 0, "F"),     # NFC, by J7 (antenna lines short)
    "U12": (30.0, 64.0, 0, "F"),     # NFC power
    "U2": (10.0, 88.0, 0, "F"),      # charger, by the battery plug
    "U3": (22.0, 90.0, 0, "F"),      # 3.3 V buck-boost
    "U8": (40.0, 90.0, 0, "F"),      # touch, by J5
    "U101": (20.0, 97.0, 0, "B"),    # codec, between the jack and the speaker plugs
    "U102": (12.0, 94.0, 0, "B"), "U103": (28.0, 94.0, 0, "B"),   # its supply switch and 1.8 V regulator
    "U120": (45.0, 100.0, 90, "B"),   # radio, by the loopstick and the jack's antenna line
    "U121": (54.0, 94.0, 0, "B"),    # its supply switch
}

# Each sheet's other parts: region and side
REGIONS = {
    "01": ((48, 60, 60, 72), "F"), "02": ((3, 80, 30, 98), "F"), "03": ((58, 30, 78, 60), "F"),
    "04": ((56, 16, 78, 30), "F"), "05": ((30, 80, 48, 98), "F"), "06": ((3, 98, 78, 104.6), "F"),
    "07": ((3, 3, 30, 28), "F"), "08": ((24, 60, 48, 80), "F"), "09": ((30, 3, 78, 16), "F"),
    "10": ((3, 30, 18, 60), "F"), "11": ((18, 26, 58, 46), "F"), "12": ((3, 60, 26, 80), "F"),
    "13": ((2, 91, 36, 108), "B"), "14": ((36, 91, 56, 108), "B"),
}
# Test points on the back, near their block
BACK_REGIONS = {
    "02": (36, 104, 46, 112), "03": (58, 30, 76, 60), "04": (58, 24, 76, 30), "07": (3, 24, 9, 40),
    "08": (36, 84, 54, 90), "12": (3, 84, 6, 90), "13": (2, 91, 36, 108), "14": (36, 91, 56, 108),
}
USB_BACK = (33.5, 104.0, 46.5, 122.0)   # the USB-C's CC resistors on the back, by the connector
GAP = 0.15
STEP = 0.5


def mm(v):
    return pcbnew.FromMM(v)


def pt(x, y):
    return pcbnew.VECTOR2I(mm(OX + x), mm(OY + y))


def at_mm(v):
    return pcbnew.ToMM(v.x) - OX, pcbnew.ToMM(v.y) - OY


def netlist():
    out = os.path.join(tempfile.mkdtemp(), "rev1.net.xml")
    subprocess.run(["kicad-cli", "sch", "export", "netlist", "--format", "kicadxml", "-o", out,
                    os.path.join(HERE, "rev1.kicad_sch")], check=True, capture_output=True)
    return ET.parse(out).getroot()


def load(fpid):
    lib, name = fpid.split(":")
    path = LIB if lib == "almanac" else f"{STOCK}/{lib}.pretty"
    fp = pcbnew.FootprintLoad(path, name)
    if fp is None:
        sys.exit(f"footprint not found: {fpid}")
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    return fp


def outline(board):
    r, k = CORNER, CORNER * (1 - 0.70710678)

    def seg(a, b):
        if abs(a[0] - b[0]) < 1e-6 and abs(a[1] - b[1]) < 1e-6:
            return                                                     # the tab's sides when depth = 2 r
        s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_SEGMENT)
        s.SetStart(pt(*a)); s.SetEnd(pt(*b)); s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1)); board.Add(s)

    def arc(start, mid, end):
        s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_ARC)
        s.SetArcGeometry(pt(*start), pt(*mid), pt(*end)); s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1))
        board.Add(s)
    # the bottom edge with the USB-C's tab (mech.py USB_TAB): out at x0, back in at x1, 0.5 mm corners
    t = M.USB_TAB
    tr, ty = t["r"], H + t["depth"]
    seg((r, 0), (W - r, 0)); seg((W, r), (W, H - r)); seg((0, H - r), (0, r))
    seg((W - r, H), (t["x1"] + tr, H))
    arc((t["x1"] + tr, H), (t["x1"] + tr * (1 - 0.70710678), H + tr * 0.70710678), (t["x1"], H + tr))
    seg((t["x1"], H + tr), (t["x1"], ty - tr))
    arc((t["x1"], ty - tr), (t["x1"] - tr * (1 - 0.70710678), ty - tr * (1 - 0.70710678)), (t["x1"] - tr, ty))
    seg((t["x1"] - tr, ty), (t["x0"] + tr, ty))
    arc((t["x0"] + tr, ty), (t["x0"] + tr * (1 - 0.70710678), ty - tr * (1 - 0.70710678)), (t["x0"], ty - tr))
    seg((t["x0"], ty - tr), (t["x0"], H + tr))
    arc((t["x0"], H + tr), (t["x0"] - tr * (1 - 0.70710678), H + tr * 0.70710678), (t["x0"] - tr, H))
    seg((t["x0"] - tr, H), (r, H))
    arc((W - r, 0), (W - k, k), (W, r)); arc((W, H - r), (W - k, H - k), (W - r, H))
    arc((r, H), (k, H - k), (0, H - r)); arc((0, r), (k, k), (r, 0))


def keepout(board, rect, name):
    x0, y0, x1, y1 = rect
    za = pcbnew.ZONE(board)
    za.SetIsRuleArea(True)
    za.SetDoNotAllowTracks(True); za.SetDoNotAllowVias(True); za.SetDoNotAllowPads(True)
    za.SetDoNotAllowZoneFills(True); za.SetDoNotAllowFootprints(True)
    ls = pcbnew.LSET()
    for layer in (pcbnew.F_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.B_Cu):
        ls.AddLayer(layer)
    za.SetLayerSet(ls)
    za.SetZoneName(name)
    o = za.Outline(); o.NewOutline()
    for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
        o.Append(mm(OX + x), mm(OY + y))
    board.Add(za)


def drawing(board, rect, layer, text, size=1.5, text_dy=0.0):
    x0, y0, x1, y1 = rect
    s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_RECT)
    s.SetStart(pt(x0, y0)); s.SetEnd(pt(x1, y1)); s.SetLayer(layer); s.SetWidth(mm(0.12)); board.Add(s)
    if text:
        t = pcbnew.PCB_TEXT(board)
        t.SetText(text); t.SetLayer(layer); t.SetPosition(pt((x0 + x1) / 2, (y0 + y1) / 2 + text_dy))
        t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size))); t.SetTextThickness(mm(0.15))
        t.SetMirrored(layer in (pcbnew.B_SilkS, pcbnew.B_Fab))
        board.Add(t)


def bbox(fp, side):
    poly = fp.GetCourtyard(pcbnew.F_CrtYd if side == "F" else pcbnew.B_CrtYd)
    b = poly.BBox() if poly.OutlineCount() else fp.GetBoundingBox(False)
    return (pcbnew.ToMM(b.GetLeft()) - OX, pcbnew.ToMM(b.GetTop()) - OY,
            pcbnew.ToMM(b.GetRight()) - OX, pcbnew.ToMM(b.GetBottom()) - OY)


def overlaps(a, b, gap=GAP):
    return not (a[2] + gap <= b[0] or b[2] + gap <= a[0] or a[3] + gap <= b[1] or b[3] + gap <= a[1])


def put(fp, x, y, rot, side):
    fp.SetPosition(pt(x, y))
    if side == "B" and not fp.IsFlipped():
        fp.Flip(fp.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
    fp.SetOrientationDegrees(rot)
    return bbox(fp, side)


def pad_at(fp, num):
    p = next(p for p in fp.Pads() if p.GetNumber() == num)
    x, y = at_mm(p.GetPosition())
    ox, oy = at_mm(fp.GetPosition())
    return x - ox, y - oy


def fix_edge(ref, fp, x, y, rot, side):
    """Rotation and place for the parts set by a feature: the jack's nose, the wheel's terminals, pad 1."""
    if ref in ("J121", "J7"):                     # pad 1 left of pad 2, seen from the front
        for r in (0, 180):
            put(fp, x, y, r, side)
            if pad_at(fp, "1")[0] < pad_at(fp, "2")[0]:
                return x, y, r
    if ref == "RV1":                              # terminals toward the board's middle (+x)
        for r in (0, 90, 180, 270):
            put(fp, 0, 0, r, side)
            dx, dy = pad_at(fp, "3")
            if dx > 5:
                return x, y, r
    if ref == "J101":                             # the nose (the -4.75 peg's side, 8.4 from the origin) down
        nose = next(p for p in fp.Pads() if p.GetNumber() == "" and pcbnew.ToMM(p.GetFPRelativePosition().x) < 0)
        for r in (0, 90, 180, 270):
            put(fp, 0, 0, r, side)
            dx, dy = (v - o for v, o in zip(at_mm(nose.GetPosition()), at_mm(fp.GetPosition())))
            if dy > 4:
                return x, H + 1.3 - 8.4, r
    if ref in ("J100", "J102", "J103"):           # mouth down: the rear pins (A1, 1) above the origin
        for r in (0, 90, 180, 270):
            put(fp, 0, 0, r, side)
            dx, dy = pad_at(fp, "A1" if ref == "J100" else "1")
            if dy < -1.5 and abs(dx) < 4:
                # the USB-C's front (local +3.70) 1.6 past the edge (mech.py USB)
                return x, (H + M.USB["overhang"] - 3.70) if ref == "J100" else y, r
    sys.exit(f"{ref}: could not orient")


class Board:
    def __init__(self):
        self.used = {"F": [], "B": []}
        for side in "FB":
            self.used[side] += [(x - HOLE_KEEP, y - HOLE_KEEP, x + HOLE_KEEP, y + HOLE_KEEP) for x, y in M.HOLES]
            self.used[side].append(ANTENNA)
        self.used["B"] += BACK_KEEP
        self.proc = PROC
        self.edge = (0.6, 0.6, W - 0.6, H - 0.6)

    def free(self, b, side, at_edge=False, sheet=None):
        e = (-2.0, -2.0, W + 2.0, H + 2.0) if at_edge else self.edge
        if b[0] < e[0] or b[1] < e[1] or b[2] > e[2] or b[3] > e[3]:
            return False
        if side == "F" and sheet != "01" and overlaps(b, self.proc, 0):
            return False
        return not any(overlaps(b, u) for u in self.used[side])

    def claim(self, b, side, fp=None):
        self.used[side].append(b)
        holes = (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH)
        if fp is not None:
            other = "F" if side == "B" else "B"
            for p in fp.Pads():
                if p.GetAttribute() in holes:
                    cx, cy = at_mm(p.GetPosition())
                    s = p.GetSize(pcbnew.F_Cu)
                    r = pcbnew.ToMM(max(s.x, s.y)) / 2 + 0.3
                    self.used[other].append((cx - r, cy - r, cx + r, cy + r))

    def place_near(self, fp, ax, ay, region, side, sheet):
        for grow in (0, 3, 6, 10, 20, 60):
            x0, y0, x1, y1 = region[0] - grow, region[1] - grow, region[2] + grow, region[3] + grow
            n = int(max(x1 - x0, y1 - y0) / STEP) + 2
            cands = sorted((i * i + j * j, ax + i * STEP, ay + j * STEP)
                           for i in range(-n, n + 1) for j in range(-n, n + 1)
                           if x0 <= ax + i * STEP <= x1 and y0 <= ay + j * STEP <= y1)
            for d, x, y in cands:
                for rot in (0, 90):
                    b = put(fp, x, y, rot, side)
                    if self.free(b, side, sheet=sheet):
                        self.claim(b, side, fp)
                        return True
        return False


def footprints(board, root, skip=(), only=None):
    """Every footprint of the schematic's netlist not in skip (and in only, if given), with its fields and pad
    nets, added to board.
    Returns ref -> (footprint, sheet number)."""
    nets = {str(k): v for k, v in board.GetNetsByName().items() if str(k)}      # the board's own, when adding

    def escaped(name):                                         # as the schematic spells a pin's own net
        if name.startswith("unconnected-("):
            return "unconnected-(" + name[13:-1].replace("/", "{slash}") + ")"
        return name
    for n in root.iter("net"):
        name = escaped(n.get("name"))
        n.set("name", name)
        if name not in nets:
            ni = pcbnew.NETINFO_ITEM(board, name); board.Add(ni); nets[name] = ni
        for node in n.iter("node"):
            nets.setdefault(("pin", node.get("ref"), node.get("pin")), name)

    comps = {}
    for c in root.iter("comp"):
        ref, fpid = c.get("ref"), c.findtext("footprint")
        if ref in skip or (only is not None and ref not in only):
            continue
        props = {p.get("name") for p in c.iter("property")}
        if not fpid or "exclude_from_board" in props:
            print(f"{ref}: not on the board")
            continue
        fp = load(fpid)
        fp.SetReference(ref); fp.SetValue(c.findtext("value") or "")
        sp = c.find("sheetpath")
        fp.SetPath(pcbnew.KIID_PATH(sp.get("tstamps") + c.findtext("tstamps")))
        fp.SetSheetname(sp.get("names"))
        fp.SetField("Description", "")                         # as the symbols (schematic parity)
        for f in c.iter("field"):                              # every symbol field, for schematic parity
            if f.get("name") not in ("Footprint", "Datasheet", "Description"):
                fp.SetField(f.get("name"), f.text or ""); fp.GetField(f.get("name")).SetVisible(False)
        if "dnp" in props:
            fp.SetDNP(True)
        for p in fp.Pads():
            name = nets.get(("pin", ref, p.GetNumber()))
            if name:
                p.SetNet(nets[name])
        if "exclude_from_bom" in props:
            fp.SetExcludedFromBOM(True)
        board.Add(fp)
        comps[ref] = (fp, sp.get("names").strip("/")[:2])
    return comps


def add_new():
    """--add: put the schematic's new parts on the board as it stands (hand changes kept): each at its FIXED place,
    or listed to place by hand. A part whose footprint changed in the schematic gets the new one in the old one's
    place (side, rotation and lock kept)."""
    root = netlist()
    board = pcbnew.LoadBoard(PCB)
    have = {fp.GetReference(): fp for fp in board.GetFootprints()}
    want = {c.get("ref"): c.findtext("footprint") for c in root.iter("comp")}
    changed = [r for r, fp in have.items() if want.get(r) and fp.GetFPIDAsString() != want[r]]
    for ref in changed:
        old = have.pop(ref)
        pos, rot, flipped, locked = old.GetPosition(), old.GetOrientationDegrees(), old.IsFlipped(), old.IsLocked()
        board.Remove(old)
        fp = footprints(board, root, only={ref})[ref][0]
        fp.SetPosition(pos)
        if flipped:
            fp.Flip(pos, pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
        fp.SetOrientationDegrees(rot); fp.SetLocked(locked)
        if fp.GetPadCount() <= 6 and not ref.startswith(("J", "SW", "U", "BZ", "RV")):
            t = fp.Reference()
            t.SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8))); t.SetTextThickness(mm(0.15))
        print(f"{ref}: {old.GetFPIDAsString()} -> {want[ref]}")
    comps = footprints(board, root, skip=set(have) | set(changed))
    for ref, (fp, _) in sorted(comps.items()):
        if ref in FIXED:
            x, y, rot, side = FIXED[ref]
            put(fp, x, y, rot, side)
            fp.SetLocked(True)
            t = fp.Reference()                                 # small parts' labels as main() makes them
            t.SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8))); t.SetTextThickness(mm(0.15))
            row_label(fp)
            print(f"{ref}: placed at {x:.2f}, {y:.2f} ({side})")
    # the rest near the parts they join, in their sheet's region, clear of everything on the board
    rest = {r: v for r, v in comps.items() if r not in FIXED}
    if rest:
        bd = Board()
        for fp in board.GetFootprints():
            if fp.GetReference() not in rest:
                side = "B" if fp.IsFlipped() else "F"
                bd.claim(bbox(fp, side), side, fp)
        members = {n.get("name"): [x.get("ref") for x in n.iter("node")] for n in root.iter("net")
                   if len(list(n.iter("node"))) <= 10}
        where = {fp.GetReference(): at_mm(fp.GetPosition()) for fp in board.GetFootprints()
                 if fp.GetReference() not in rest}
        for ref, (fp, sheet) in sorted(rest.items()):
            region, side = REGIONS[sheet]
            near = [where[m] for ms in members.values() if ref in ms for m in ms if m in where and m != ref]
            ax, ay = (sum(p[0] for p in near) / len(near), sum(p[1] for p in near) / len(near)) if near else \
                ((region[0] + region[2]) / 2, (region[1] + region[3]) / 2)
            if bd.place_near(fp, round(ax * 2) / 2, round(ay * 2) / 2, region, side, sheet):
                where[ref] = at_mm(fp.GetPosition())
                t = fp.Reference()
                if fp.GetPadCount() <= 6 and not ref.startswith(("J", "SW", "U")):
                    t.SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8))); t.SetTextThickness(mm(0.15))
                row_label(fp)
                print(f"{ref}: placed near its parts at {where[ref][0]:.2f}, {where[ref][1]:.2f} ({side})")
            else:
                print(f"{ref}: no room: added at the origin, place it by hand")
    board.BuildConnectivity()
    pcbnew.SaveBoard(PCB, board)
    print(f"{PCB}: {len(comps)} parts added, {len(changed)} footprints changed")


def main():
    if "--add" in sys.argv:
        return add_new()
    if os.path.exists(PCB) and "--force" not in sys.argv:
        sys.exit("rev1.kicad_pcb exists: it is the source now (use --force to start again, --add for new parts)")
    root = netlist()
    board = pcbnew.NewBoard(PCB)
    board.SetCopperLayerCount(4)
    ds = board.GetDesignSettings()
    ds.SetBoardThickness(mm(1.6))
    outline(board)
    comps = footprints(board, root)

    for i, (x, y) in enumerate(M.HOLES):
        fp = load("MountingHole:MountingHole_2.2mm_M2")
        fp.SetReference(f"H{i + 1}"); fp.SetPosition(pt(x, y)); fp.SetBoardOnly(True); fp.SetLocked(True)
        board.Add(fp)

    keepout(board, ANTENNA, "radio antenna: no copper, no parts (all layers)")
    drawing(board, PROC, pcbnew.F_Fab, "PROCESSOR BLOCK (chip not chosen)", 1.2)
    drawing(board, PROC, pcbnew.Dwgs_User, "")
    drawing(board, PANEL, pcbnew.F_Fab, "LS044Q7DH01 panel: parts < 2 mm", 1.5, -20.0)
    drawing(board, (M.BATTERY["x0"], M.BATTERY["y0"], M.BATTERY["x1"], M.BATTERY["y1"]), pcbnew.B_SilkS,
            "BATTERY BL-5C")
    drawing(board, (D["x0"], D["y0"], D["x1"], D["y1"]), pcbnew.B_Fab, "battery door opening", 1.0, 19.0)
    drawing(board, (M.BAY["x0"], 0.8, M.BAY["x1"], M.BAY["y1"] - 0.8), pcbnew.B_SilkS,
            "MODULE BAY: cartridge slides in from the top", 1.2, -6.0)
    for s in M.SPEAKERS:
        drawing(board, (s["cx"] - s["w"] / 2, s["y0"], s["cx"] + s["w"] / 2, s["y0"] + s["l"]), pcbnew.B_Fab,
                "speaker", 1.0)
    lp = M.LOOPSTICK
    drawing(board, (lp["x0"], lp["cy"] - lp["d"] / 2, lp["x1"], lp["cy"] + lp["d"] / 2), pcbnew.B_Fab,
            "AM loopstick", 1.0)

    bd = Board()
    placed = {}
    for ref, (x, y, rot, side) in FIXED.items():
        fp = comps[ref][0]
        if rot is None or y is None:
            x, y, rot = fix_edge(ref, fp, x, y, rot, side)
        b = put(fp, x, y, rot, side)
        if not bd.free(b, side, at_edge=True, sheet="01"):
            print(f"note: {ref} at its fixed place touches a keep-out or another part")
        bd.claim(b, side, fp)
        placed[ref] = (x, y)
        fp.SetLocked(True)
    # fiducials for the assembly machine: three a side, far apart, clear of everything
    for i, (x, y, side) in enumerate(FIDUCIALS):
        fp = load("Fiducial:Fiducial_1mm_Mask2mm")
        fp.SetReference(f"FID{i + 1}"); board.Add(fp)
        b = put(fp, x, y, 0, side)
        if not bd.free(b, side):
            print(f"warning: FID{i + 1} overlaps something")
        bd.claim(b, side, fp)
        fp.SetBoardOnly(True); fp.SetExcludedFromBOM(True); fp.SetLocked(True)
    for ref, (x, y, rot, side) in CHIPS.items():
        fp = comps[ref][0]
        b = put(fp, x, y, rot, side)
        if not bd.free(b, side):
            print(f"warning: {ref} at its place overlaps something")
        bd.claim(b, side, fp)
        placed[ref] = (x, y)

    big = {n.get("name") for n in root.iter("net") if len(list(n.iter("node"))) > 10}
    pins, members = {}, {}
    for n in root.iter("net"):
        members[n.get("name")] = [node.get("ref") for node in n.iter("node")]
        if n.get("name") not in big:
            for node in n.iter("node"):
                pins.setdefault(node.get("ref"), set()).add(n.get("name"))
    usb_nets = {net for net in pins.get("J100", ()) if net not in ("VBUS",)}

    todo = [r for r in comps if r not in placed]

    def score(r):
        return -sum(1 for net in pins.get(r, ()) for m in members[net] if m in placed)
    while todo:
        todo.sort(key=score)
        ref = todo.pop(0)
        fp, sheet = comps[ref]
        region, side = REGIONS[sheet]
        if ref.startswith("TP"):
            region, side = BACK_REGIONS.get(sheet, region), "B"
        elif sheet == "02" and pins.get(ref, set()) & usb_nets:
            region, side = USB_BACK, "B"
        near = [placed[m] for net in pins.get(ref, ()) for m in members[net] if m in placed and m != ref]
        if near:
            ax = sum(p[0] for p in near) / len(near); ay = sum(p[1] for p in near) / len(near)
        else:
            ax, ay = (region[0] + region[2]) / 2, (region[1] + region[3]) / 2
        if not bd.place_near(fp, round(ax * 2) / 2, round(ay * 2) / 2, region, side, sheet):
            print(f"warning: no room for {ref}")
            continue
        placed[ref] = at_mm(fp.GetPosition())

    for fp, _ in comps.values():
        if fp.GetPadCount() <= 6 and not fp.GetReference().startswith(("J", "SW", "U", "BZ", "RV")):
            t = fp.Reference()
            t.SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8))); t.SetTextThickness(mm(0.15))
        row_label(fp)

    board.BuildConnectivity()
    pcbnew.SaveBoard(PCB, board)
    print(f"wrote {PCB}: {len(comps)} parts")


if __name__ == "__main__":
    main()
