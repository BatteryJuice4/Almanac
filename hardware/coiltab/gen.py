#!/usr/bin/env python3
"""The coil tab (2026-12-28): a small board in Rev 1's battery door that joins the NFC + Qi coil to the main board.

The coil is glued inside the battery door (user, 2026-12-28; docs/decisions.md), so a battery swap leaves it in
place. Its four leads are soldered to this tab, which sits on a pedestal of the door; two 2-pin spring blocks on it
press on the main board's gold pads J121 (Qi) and J7 (NFC) when the door is closed.

  python3 hardware/coiltab/gen.py            # coiltab.kicad_sch
  python3 hardware/coiltab/gen.py --pcb      # also coiltab.kicad_pcb, placed and routed (refuses to overwrite
                                             # one without --force)

24 x 6.5 mm, 2 layers, 0.8 mm (the springs' tails are 0.8 long: flush). Places from hardware/rev1/mech.py (TAB,
CONTACT_PADS, SPRING): the blocks 12.5 mm apart as the main board's pad pairs, two 1.2 mm holes on the door's
locating pins. Board coordinates are the main board's as seen from the front (the tab's part side faces the main
board's back, so seen from the front it reads the same way round): pin 1 of each pair is on the left.
"""
import os
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
sys.path.insert(0, os.path.join(HERE, "..", "rev1"))
from kisch import Sheet, stock, uid  # noqa: E402
import mech as M  # noqa: E402

PROJECT = "coiltab"
DATE = "2026-12-28"
ROOT_UUID = uid(PROJECT, "root")
LIB = os.path.join(HERE, "..", "rev0", "almanac.pretty")

W, L, T = M.TAB["w"], M.TAB["l"], M.TAB["t"]
PAIR = (M.CONTACT_PADS[1][1] - M.CONTACT_PADS[0][1]) / 2      # 6.25: each block's centre from the tab's centre
PITCH = M.SPRING["pitch"]
Y_PINS, Y_LEADS = 0.5, -2.3                                   # the springs' row and the leads' pads (y down)
Y0, Y1 = -L / 2 + M.TAB["dy"], L / 2 + M.TAB["dy"]            # the board's edges: -4.0 .. 2.5
HOLES = [(-(W / 2 - 1.5), Y_PINS), (W / 2 - 1.5, Y_PINS)]     # on the door's locating pins (mech: 1.0 pins)
NETS = (("J1", "Qi coil", ("QI_COIL", "QI_AC2"), -PAIR), ("J2", "NFC loop", ("NFC_ANT1", "NFC_ANT2"), PAIR))
SPRING_SRC = {"MPN": "YZ188815093P-02025-03", "LCSC": "C5200667", "Fit": "hand",
              "Note": "2 spring pins at 2.54, 7.0 mm working height, 120 g each; through-hole"}


def schematic():
    s = Sheet("root", PROJECT, "/" + ROOT_UUID, title="Almanac coil tab (Rev 1's battery door)", page=1)
    s.uuid = ROOT_UUID
    s.date, s.rev = DATE, "0.1"
    s.comments = ["The NFC + Qi coil's leads to spring contacts on the main board's J121 and J7 (hardware/coiltab)",
                  "Draft: not reviewed, not ordered"]
    J2, J4 = "Connector_Generic:Conn_01x02", "Connector_Generic:Conn_01x04"
    s.use(J2, stock("Connector_Generic", "Conn_01x02"))
    s.use(J4, stock("Connector_Generic", "Conn_01x04"))
    for i, (ref, name, nets, _) in enumerate(NETS):
        at = (152.4, 88.9 + i * 25.4)
        s.symbol(J2, ref, name, at, footprint="almanac:XYZ_YZ188815093P-02025_2P_P2.54mm", props=dict(SPRING_SRC),
                 ref_at=(at[0] + 2.54, at[1] - 2.54), val_at=(at[0] + 2.54, at[1] + 5.08))
        for n, net in enumerate(nets):
            s.term(J2, at, str(n + 1), "label", net, length=7.62)
    j3 = (101.6, 101.6)
    s.symbol(J4, "J3", "coil leads", j3, footprint="almanac:CoilTab_LeadPads", in_bom=False,
             props={"Note": "solder pads: 1-2 the Qi coil (TDK WR222230-26M8-G), 3-4 the NFC loop"},
             ref_at=(j3[0] - 2.54, j3[1] - 7.62), val_at=(j3[0] - 2.54, j3[1] + 10.16))
    for n, net in enumerate(NETS[0][2] + NETS[1][2]):
        s.term(J4, j3, str(n + 1), "label", net, length=7.62)
    s.text("J1 presses on the main board's J121 (Qi), J2 on J7 (NFC), pin 1 on pin 1. The coil's leads are\n"
           "soldered to J3 by hand. No ground: the coil and the loop float here, as on the main board's plugs.\n"
           "Board 24 x 6.5 mm, 2 layers, 0.8 mm, ENIG; it rests on the battery door's pedestal (hardware/case).",
           (63.5, 152.4))
    s.write(os.path.join(HERE, "coiltab.kicad_sch"), root=True)
    pro = os.path.join(HERE, "coiltab.kicad_pro")
    if not os.path.exists(pro):
        with open(pro, "w") as f:
            f.write('{\n  "meta": { "filename": "coiltab.kicad_pro", "version": 3 },\n'
                    '  "sheets": [],\n  "text_variables": {}\n}\n')
    with open(os.path.join(HERE, "fp-lib-table"), "w") as f:
        f.write('(fp_lib_table\n  (version 7)\n  (lib (name "almanac") (type "KiCad") (uri "${KIPRJMOD}/../rev0/'
                'almanac.pretty") (options "") (descr "Almanac\'s own footprints (rev0/footprints.py)"))\n)\n')


def board():
    import pcbnew
    pcb = os.path.join(HERE, "coiltab.kicad_pcb")
    if os.path.exists(pcb) and "--force" not in sys.argv:
        sys.exit("coiltab.kicad_pcb exists: it is the source now (use --force to start again)")
    out = os.path.join(tempfile.mkdtemp(), "coiltab.net.xml")
    subprocess.run(["kicad-cli", "sch", "export", "netlist", "--format", "kicadxml", "-o", out,
                    os.path.join(HERE, "coiltab.kicad_sch")], check=True, capture_output=True)
    root = ET.parse(out).getroot()
    mm = pcbnew.FromMM
    O = (100.0, 100.0)  # the tab's centre (between the two blocks) on KiCad's page
    pt = lambda x, y: pcbnew.VECTOR2I(mm(O[0] + x), mm(O[1] + y))  # noqa: E731
    b = pcbnew.NewBoard(pcb)
    ds = b.GetDesignSettings()
    ds.SetBoardThickness(mm(T))
    ds.m_CopperEdgeClearance = mm(0.3)
    corners = [(-W / 2, Y0), (W / 2, Y0), (W / 2, Y1), (-W / 2, Y1)]
    for i in range(4):
        sh = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_SEGMENT)
        sh.SetStart(pt(*corners[i])); sh.SetEnd(pt(*corners[(i + 1) % 4]))
        sh.SetLayer(pcbnew.Edge_Cuts); sh.SetWidth(mm(0.1)); b.Add(sh)
    for hx, hy in HOLES:                                       # the locating holes: 1.2 mm, cut in the outline
        sh = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_CIRCLE)
        sh.SetCenter(pt(hx, hy)); sh.SetEnd(pt(hx + 0.6, hy))
        sh.SetLayer(pcbnew.Edge_Cuts); sh.SetWidth(mm(0.1)); b.Add(sh)
    nets, pins = {}, {}
    for n in root.iter("net"):
        ni = pcbnew.NETINFO_ITEM(b, n.get("name")); b.Add(ni); nets[n.get("name")] = ni
        for node in n.iter("node"):
            pins[(node.get("ref"), node.get("pin"))] = n.get("name")
    place = {"J1": (-PAIR, Y_PINS), "J2": (PAIR, Y_PINS), "J3": (0.0, Y_LEADS)}
    fps = {}
    for c in root.iter("comp"):
        ref, fpid = c.get("ref"), c.findtext("footprint")
        name = fpid.split(":")[1]
        fp = pcbnew.FootprintLoad(LIB, name)
        fp.SetFPID(pcbnew.LIB_ID("almanac", name))
        fp.SetReference(ref); fp.SetValue(c.findtext("value") or "")
        sp = c.find("sheetpath")
        fp.SetPath(pcbnew.KIID_PATH(sp.get("tstamps") + c.findtext("tstamps")))
        fp.SetField("Description", "")                         # as the symbols (schematic parity)
        for f in c.iter("field"):                              # the symbol's fields, for schematic parity
            if f.get("name") in ("MPN", "LCSC", "Fit", "Note"):
                fp.SetField(f.get("name"), f.text or "")
                fp.GetField(f.get("name")).SetVisible(False)
        for p in fp.Pads():
            net = pins.get((ref, p.GetNumber()))
            if net:
                p.SetNet(nets[net])
        if ref == "J3":                                         # solder pads, not a part: out of the BOM
            fp.SetExcludedFromBOM(True)
        fp.SetPosition(pt(*place[ref]))
        fp.Reference().SetVisible(False)
        b.Add(fp); fps[ref] = fp
    # tracks: each lead's pad straight down to its spring pin, 0.8 mm (Qi carries up to about 0.5 A rms)
    for i, x in enumerate((-PAIR - PITCH / 2, -PAIR + PITCH / 2, PAIR - PITCH / 2, PAIR + PITCH / 2)):
        net = (NETS[0][2] + NETS[1][2])[i]
        t = pcbnew.PCB_TRACK(b)
        t.SetStart(pt(x, Y_LEADS)); t.SetEnd(pt(x, Y_PINS)); t.SetWidth(mm(0.8))
        t.SetLayer(pcbnew.F_Cu); t.SetNet(nets.get(net) or nets["/" + net]); b.Add(t)

    def text(s, x, y, layer, size=0.8, mirror=False):
        t = pcbnew.PCB_TEXT(b)
        t.SetText(s); t.SetLayer(layer); t.SetPosition(pt(x, y)); t.SetMirrored(mirror)
        t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size))); t.SetTextThickness(mm(0.15)); b.Add(t)
    # the underside (it rests on the pedestal): above the pins' pads and between the blocks
    text("github.com/BatteryJuice4/Almanac", 0, -3.0, pcbnew.B_SilkS, 0.8, mirror=True)
    text("coil tab 0.1", 6.0, -1.65, pcbnew.B_SilkS, 0.8, mirror=True)
    text("CERN-OHL-S-2.0", -5.0, -1.65, pcbnew.B_SilkS, 0.8, mirror=True)
    text("Almanac", 0, 1.0, pcbnew.B_SilkS, 0.8, mirror=True)
    text("Qi", -PAIR, -0.6, pcbnew.F_Fab, 0.6)
    text("NFC", PAIR, -0.6, pcbnew.F_Fab, 0.6)
    for cx in (-PAIR, PAIR):                                   # pin 1 of each block
        text("1", cx - PITCH / 2 - 1.9, Y_PINS, pcbnew.F_SilkS, 0.8)
    b.Save(pcb)
    print("wrote", pcb)


if __name__ == "__main__":
    schematic()
    print("wrote", os.path.join(HERE, "coiltab.kicad_sch"))
    if "--pcb" in sys.argv:
        board()
