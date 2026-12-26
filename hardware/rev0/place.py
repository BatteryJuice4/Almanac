#!/usr/bin/env python3
"""Rev 0: make rev0.kicad_pcb from the schematic and place the parts (a first draft for review).

Run once: `python3 place.py` (KiCad 10's pcbnew module). It reads the schematic's netlist through kicad-cli,
loads every footprint, gives each pad its net, draws the proposed outline and mounting holes and places the parts:
the connectors, buttons and chips at the positions below, the small parts near the chip they connect to.
Once the board has been changed in KiCad by hand, the .kicad_pcb is the source: don't run this again over it
(it refuses unless --force).

Coordinates are millimetres from the board's top-left corner, seen from the FRONT (the screen side), which is
KiCad's F side. F = the screen side: the machine-placed parts (all under 2 mm tall, in the gap behind the panel),
the buttons below the screen, the infrared parts and card socket along the top edge. B = the back: the hand-fitted
module, connectors, buzzer and test points, and the battery bay. The proposal is written up in README.md
("Placement").
"""
import os
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
PCB = os.path.join(HERE, "rev0.kicad_pcb")
STOCK = "/usr/share/kicad/footprints"

# ---- the board (proposed: the user decides the outline, connector positions and holes) ----
W, H = 80.0, 130.0          # board; the case would be about 86 x 136
CORNER = 3.0                # corner radius
OX, OY = 100.0, 100.0       # where the board's corner sits on KiCad's page
HOLES = [(3.5, 3.5), (76.5, 3.5), (3.5, 126.5), (52.5, 126.5)]   # M2, 2.2 mm
PANEL = (2.4, 10.0, 77.6, 104.8)      # LS044Q7DH01 glass, portrait (75.2 x 94.8), behind it only parts < 2 mm
ANTENNA = (55.5, 70.0, 80.0, 87.0)    # RM2 antenna end of the module: no parts on the front there
# ... and no copper on either layer beyond the module's end and between its two rows of pads (they stay reachable)
ANTENNA_COPPER = [(56.0, 70.0), (80.0, 70.0), (80.0, 75.5), (75.8, 75.5), (75.8, 87.0), (60.5, 87.0),
                  (60.5, 75.5), (56.0, 75.5)]
BATTERY = (2.0, 40.0, 55.0, 74.0)     # BL-5C (53 x 34 x 5.5) on the back: no parts there
# The cartridge (user, 2026-12-25): a module slides down into the top of the back, over the board, into J9 (a
# right-angle card-edge socket, its mouth up at y 22). The bay above it stays empty on the back; the cartridge
# may stick out above the top edge, as a game cartridge does.
MODULE_BAY = (10.0, 0.8, 70.0, 21.2)
# NFC + Qi as one combined coil (user, 2026-12-25), lying on the battery, centred on it: two Almanacs back to back
# (or an Almanac and a phone) line up there. Off the board: only its two cables, J7 (NFC) and J10 (Qi).
COIL = (10.5, 42.0, 46.5, 72.0)

# Parts placed by hand: ref -> (x, y, rotation, side)
FIXED = {
    # the module on the back, USB-C at the bottom edge, its radio's antenna end up (ANTENNA keep-out)
    "U1": (68.2, 102.6, 0, "B"),
    # top edge, front: card socket (card goes in from the top), IrDA, remote receiver and LED looking up
    "J6": (14.2, 9.2, 180, "F"),
    "U15": (40.0, 4.7, 180, "F"),
    "D21": (52.0, 1.7, 0, "F"),
    "U14": (62.0, 2.0, 0, "F"),
    # the panel's FPC leaves its long edge (right side in portrait) and folds back to J3
    "J3": (69.0, 56.4, 90, "F"),
    # the touch panel's tail folds round the panel's bottom edge to J5
    "J5": (40.0, 99.0, 0, "F"),
    # buttons below the screen: APP1-2 | d-pad | APP3-4, power bottom-left
    "SW2": (9.0, 110.0, 0, "F"), "SW3": (21.0, 110.0, 0, "F"),
    "SW7": (40.0, 109.5, 0, "F"),
    "SW10": (32.0, 116.0, 0, "F"), "SW11": (48.0, 116.0, 0, "F"),
    "SW9": (40.0, 122.5, 0, "F"),
    "SW5": (59.0, 110.0, 0, "F"), "SW6": (71.0, 110.0, 0, "F"),
    # the right side (user, 2026-12-25): volume up, volume down and power, pressed from the edge (B3U-3000P on the
    # back, plunger out)
    "SW4": (77.6, 46.0, 90, "B"), "SW8": (77.6, 54.0, 90, "B"), "SW1": (77.6, 66.0, 90, "B"),
    # spare matrix places: a row on the back, fitted only for tests
    **{f"SW{n}": (6.0 + 7.0 * i, 119.0, 0, "B") for i, n in enumerate((12, 13, 14, 15, 16))},
    # back: battery and Qi connectors below the battery bay, the meter link between battery and charger
    "J1": (8.0, 80.5, 180, "B"),
    "J10": (20.0, 80.5, 180, "B"),
    "J2": (30.5, 80.0, 90, "B"),
    # the cartridge slot: top of the back, centred, mouth up (user, 2026-12-25)
    "J9": (40.0, 22.0, 180, "B"),   # (180: the back side flips it; mouth up)
    "BZ1": (44.0, 123.0, 0, "B"),   # at the bottom edge: the case ducts it to the bottom grille
    # cables: NFC antenna (from the combined coil on the battery), front light (panel corners), wheel (side),
    # vibration motor
    "J7": (16.0, 36.5, 0, "B"),
    "J4": (72.0, 30.0, 270, "B"),
    "J11": (4.6, 22.0, 270, "B"),
    "J8": (44.0, 101.0, 0, "B"),
}

# Chips placed by hand: ref -> (x, y, rotation); all on the front, under the panel
CHIPS = {
    "U7": (66.0, 22.0, 0),     # clock
    "U11": (30.0, 18.5, 0),    # NFC (clear of J9's solder tabs, which come through)
    "U12": (18.0, 26.0, 0),
    "U10": (27.0, 10.0, 0),    # card power
    "U13": (60.0, 12.0, 0),    # infrared power
    "U5": (60.0, 40.0, 0),     # 5 V boost for the panel
    "U6": (60.0, 66.0, 0),     # front light
    "U2": (16.0, 50.0, 0),     # charger
    "U3": (32.0, 50.0, 0),     # 3.3 V buck-boost
    "U4": (44.0, 40.0, 0),     # enable expander
    "U9": (20.0, 96.0, 0),     # keypad scanner
    "U8": (52.0, 94.0, 0),     # touch
    "U16": (34.0, 66.0, 0),    # module power
    "U17": (26.0, 38.0, 0), "U18": (54.0, 38.0, 0),   # module buffers, under the slot (front)
}

# Where each sheet's other parts go: x0, y0, x1, y1 (front unless the part is a test point or cable)
REGIONS = {
    "01": (40, 60, 56, 104), "02": (4, 34, 50, 62), "03": (46, 28, 66, 72), "04": (58, 14, 78, 30),
    "05": (44, 86, 62, 104), "06": (4, 84, 40, 104), "07": (4, 4, 30, 30), "08": (14, 12, 48, 34),
    "09": (46, 4, 78, 18), "10": (30, 84, 50, 104), "11": (22, 34, 60, 46), "12": (4, 58, 30, 72),
}
# On the back: test points and the board-side parts with nothing on the front
BACK_REGIONS = {
    "01": (40, 104, 55, 120), "02": (30, 76, 55, 86), "03": (58, 36, 78, 66), "04": (58, 36, 78, 66),
    "07": (2, 24, 26, 38), "08": (2, 24, 26, 38), "12": (14, 76, 30, 86),
}
GAP = 0.15                  # between courtyards
STEP = 0.5                  # search grid


def mm(v):
    return pcbnew.FromMM(v)


def pt(x, y):
    return pcbnew.VECTOR2I(mm(OX + x), mm(OY + y))


def netlist():
    out = os.path.join(tempfile.mkdtemp(), "rev0.net.xml")
    subprocess.run(["kicad-cli", "sch", "export", "netlist", "--format", "kicadxml", "-o", out,
                    os.path.join(HERE, "rev0.kicad_sch")], check=True, capture_output=True)
    return ET.parse(out).getroot()


def load(fpid):
    lib, name = fpid.split(":")
    path = os.path.join(HERE, "almanac.pretty") if lib == "almanac" else f"{STOCK}/{lib}.pretty"
    fp = pcbnew.FootprintLoad(path, name)
    if fp is None:
        sys.exit(f"footprint not found: {fpid}")
    fp.SetFPID(pcbnew.LIB_ID(lib, name))
    return fp


def outline(board):
    r = CORNER
    def seg(a, b):
        s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_SEGMENT)
        s.SetStart(pt(*a)); s.SetEnd(pt(*b))
        s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1)); board.Add(s)
    def arc(c, start, mid, end):
        s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_ARC)
        s.SetArcGeometry(pt(*start), pt(*mid), pt(*end))
        s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1)); board.Add(s)
    k = r * (1 - 0.70710678)
    seg((r, 0), (W - r, 0)); seg((W, r), (W, H - r)); seg((W - r, H), (r, H)); seg((0, H - r), (0, r))
    arc(None, (W - r, 0), (W - k, k), (W, r))
    arc(None, (W, H - r), (W - k, H - k), (W - r, H))
    arc(None, (r, H), (k, H - k), (0, H - r))
    arc(None, (0, r), (k, k), (r, 0))


def keepout(board, poly, name):
    za = pcbnew.ZONE(board)
    za.SetIsRuleArea(True)
    za.SetDoNotAllowTracks(True); za.SetDoNotAllowVias(True); za.SetDoNotAllowPads(True)
    za.SetDoNotAllowZoneFills(True); za.SetDoNotAllowFootprints(False)
    ls = pcbnew.LSET(); ls.AddLayer(pcbnew.F_Cu); ls.AddLayer(pcbnew.B_Cu)
    za.SetLayerSet(ls)
    za.SetZoneName(name)
    o = za.Outline(); o.NewOutline()
    for x, y in poly:
        o.Append(mm(OX + x), mm(OY + y))
    board.Add(za)


def drawing(board, rect, layer, text, width=0.12, text_dy=0.0):
    x0, y0, x1, y1 = rect
    s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_RECT)
    s.SetStart(pt(x0, y0)); s.SetEnd(pt(x1, y1)); s.SetLayer(layer); s.SetWidth(mm(width))
    board.Add(s)
    t = pcbnew.PCB_TEXT(board)
    t.SetText(text); t.SetLayer(layer); t.SetPosition(pt((x0 + x1) / 2, (y0 + y1) / 2 + text_dy))
    t.SetTextSize(pcbnew.VECTOR2I(mm(1.5), mm(1.5))); t.SetTextThickness(mm(0.2))
    if layer in (pcbnew.B_SilkS, pcbnew.B_Fab):
        t.SetMirrored(True)
    board.Add(t)


def bbox(fp, side):
    """Courtyard box in board coordinates (mm), from the footprint as placed."""
    layer = pcbnew.F_CrtYd if side == "F" else pcbnew.B_CrtYd
    poly = fp.GetCourtyard(layer)
    b = poly.BBox() if poly.OutlineCount() else fp.GetBoundingBox(False)
    return (pcbnew.ToMM(b.GetLeft()) - OX, pcbnew.ToMM(b.GetTop()) - OY,
            pcbnew.ToMM(b.GetRight()) - OX, pcbnew.ToMM(b.GetBottom()) - OY)


def overlaps(a, b, gap=GAP):
    return not (a[2] + gap <= b[0] or b[2] + gap <= a[0] or a[3] + gap <= b[1] or b[3] + gap <= a[1])


class Board:
    def __init__(self, board):
        self.board = board
        self.used = {"F": [], "B": []}
        m = 0.6
        for side in "FB":
            self.used[side] += [(x - 2.4, y - 2.4, x + 2.4, y + 2.4) for x, y in HOLES]
            pass
        self.used["F"].append(ANTENNA)
        self.used["B"].append((56.0, 70.0, 80.0, 75.5))
        self.used["B"].append(BATTERY)
        self.used["B"].append(MODULE_BAY)
        self.edge = (m, m, W - m, H - m)

    def reserve(self):
        self.used["F"].append((0, PANEL[3], W, H))             # below the screen: buttons only (FIXED)

    def put(self, fp, x, y, rot, side):
        fp.SetPosition(pt(x, y))
        if side == "B" and not fp.IsFlipped():
            fp.Flip(fp.GetPosition(), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
        fp.SetOrientationDegrees(rot)
        return bbox(fp, side)

    def free(self, b, side, at_edge=False):
        e = (-0.6, -0.6, W + 0.6, H + 0.6) if at_edge else self.edge
        if b[0] < e[0] or b[1] < e[1] or b[2] > e[2] or b[3] > e[3]:
            return False
        return not any(overlaps(b, u) for u in self.used[side])

    def claim(self, b, side, fp=None):
        self.used[side].append(b)
        # through-hole pins come out on the other side
        holes = (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH)
        if fp is not None and any(p.GetAttribute() in holes for p in fp.Pads()):
            other = "F" if side == "B" else "B"
            for p in fp.Pads():
                if p.GetAttribute() in holes:
                    c = p.GetPosition(); r = pcbnew.ToMM(max(p.GetSize(pcbnew.F_Cu).x, p.GetSize(pcbnew.F_Cu).y)) / 2 + 0.3
                    cx, cy = pcbnew.ToMM(c.x) - OX, pcbnew.ToMM(c.y) - OY
                    self.used[other].append((cx - r, cy - r, cx + r, cy + r))

    def place_near(self, fp, ax, ay, region, side):
        """The free spot nearest (ax, ay) inside region (grown if it is full)."""
        for grow in (0, 3, 6, 10, 20, 60):
            x0, y0, x1, y1 = region[0] - grow, region[1] - grow, region[2] + grow, region[3] + grow
            best = None
            n = int(max(x1 - x0, y1 - y0) / STEP) + 2
            cands = []
            for i in range(-n, n + 1):
                for j in range(-n, n + 1):
                    x, y = ax + i * STEP, ay + j * STEP
                    if x0 <= x <= x1 and y0 <= y <= y1:
                        cands.append(((i * i + j * j), x, y))
            cands.sort()
            for d, x, y in cands:
                if best and d > best[0]:
                    break
                for rot in (0, 90):
                    b = self.put(fp, x, y, rot, side)
                    if self.free(b, side):
                        if not best or d < best[0]:
                            best = (d, x, y, rot)
                        break
            if best:
                b = self.put(fp, best[1], best[2], best[3], side)
                self.claim(b, side, fp)
                return True
        return False


def main():
    if os.path.exists(PCB) and "--force" not in sys.argv:
        sys.exit("rev0.kicad_pcb exists: it is the source now (use --force to start again)")
    root = netlist()
    board = pcbnew.NewBoard(PCB)
    board.GetDesignSettings().SetBoardThickness(mm(1.6))
    outline(board)

    nets = {}
    for n in root.iter("net"):
        name = n.get("name")
        ni = pcbnew.NETINFO_ITEM(board, name)
        board.Add(ni)
        nets[name] = ni
        for node in n.iter("node"):
            nets.setdefault(("pin", node.get("ref"), node.get("pin")), name)

    comps = {}
    for c in root.iter("comp"):
        ref = c.get("ref")
        fpid = c.findtext("footprint")
        if not fpid:
            print(f"{ref}: no footprint (off the board)")
            continue
        fp = load(fpid)
        fp.SetReference(ref)
        fp.SetValue(c.findtext("value") or "")
        sp = c.find("sheetpath")
        fp.SetPath(pcbnew.KIID_PATH(sp.get("tstamps") + c.findtext("tstamps")))
        fp.SetSheetname(sp.get("names"))
        for p in fp.Pads():
            name = nets.get(("pin", ref, p.GetNumber()))
            if name:
                p.SetNet(nets[name])
        board.Add(fp)
        comps[ref] = (fp, sp.get("names").strip("/")[:2])

    for i, (x, y) in enumerate(HOLES):
        fp = load("MountingHole:MountingHole_2.2mm_M2")
        fp.SetReference(f"H{i + 1}")
        fp.SetPosition(pt(x, y))
        board.Add(fp)

    keepout(board, ANTENNA_COPPER, "RM2 antenna: no copper")
    drawing(board, BATTERY, pcbnew.B_SilkS, "BATTERY BL-5C 53x34x5.5")
    drawing(board, MODULE_BAY, pcbnew.B_SilkS, "MODULE BAY: cartridge slides in from the top")
    drawing(board, COIL, pcbnew.B_Fab, "NFC + Qi coil (on the battery)", text_dy=10.0)
    drawing(board, PANEL, pcbnew.F_Fab, "LS044Q7DH01 panel: parts < 2 mm")
    drawing(board, PANEL, pcbnew.Dwgs_User, "")

    bd = Board(board)
    placed = {}
    for ref, (x, y, rot, side) in FIXED.items():
        fp = comps[ref][0]
        b = bd.put(fp, x, y, rot, side)
        if not bd.free(b, side, at_edge=True):
            print(f"warning: {ref} at its fixed place overlaps something")
        bd.claim(b, side, fp)
        placed[ref] = (x, y)
    bd.reserve()
    for ref, (x, y, rot) in CHIPS.items():
        fp = comps[ref][0]
        b = bd.put(fp, x, y, rot, "F")
        if not bd.free(b, "F"):
            print(f"warning: {ref} at its place overlaps something")
        bd.claim(b, "F", fp)
        placed[ref] = (x, y)

    # small parts: near the placed parts they share signal nets with (not the big rails)
    big = {n.get("name") for n in root.iter("net") if len(list(n.iter("node"))) > 10}
    pins = {}
    for n in root.iter("net"):
        if n.get("name") in big:
            continue
        for node in n.iter("node"):
            pins.setdefault(node.get("ref"), set()).add(n.get("name"))
    members = {}
    for n in root.iter("net"):
        members[n.get("name")] = [node.get("ref") for node in n.iter("node")]

    todo = [r for r in comps if r not in placed]
    # the most connected first, so a chip's own parts settle around it before the rest
    def score(r):
        return -sum(1 for net in pins.get(r, ()) for m in members[net] if m in placed)
    while todo:
        todo.sort(key=score)
        ref = todo.pop(0)
        fp, sheet = comps[ref]
        tp = ref.startswith("TP")
        side = "B" if tp else "F"
        region = (BACK_REGIONS.get(sheet, REGIONS[sheet]) if tp else REGIONS[sheet])
        near = [placed[m] for net in pins.get(ref, ()) for m in members[net] if m in placed and m != ref]
        if near:
            ax = sum(p[0] for p in near) / len(near); ay = sum(p[1] for p in near) / len(near)
        else:
            ax, ay = (region[0] + region[2]) / 2, (region[1] + region[3]) / 2
        if not bd.place_near(fp, round(ax * 2) / 2, round(ay * 2) / 2, region, side):
            print(f"warning: no room for {ref}")
            continue
        p = fp.GetPosition()
        placed[ref] = (pcbnew.ToMM(p.x) - OX, pcbnew.ToMM(p.y) - OY)

    # small reference text on the small parts, so the draft stays readable (tidied properly with the routing)
    for fp, _ in comps.values():
        if fp.GetPadCount() <= 6 and not fp.GetReference().startswith(("J", "SW", "U", "BZ")):
            t = fp.Reference()
            t.SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8))); t.SetTextThickness(mm(0.15))

    board.BuildConnectivity()
    pcbnew.SaveBoard(PCB, board)
    print(f"wrote {PCB}: {len(comps)} parts")


if __name__ == "__main__":
    main()
