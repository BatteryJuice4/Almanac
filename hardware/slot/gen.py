#!/usr/bin/env python3
"""The slot board (user, 2026-12-25): the cartridge socket on a small board of its own, soldered onto the main
board's back by its castellated edge. It lifts the cartridge 1 mm, so a module has more room for parts on its inner
face (about 2.6 mm instead of 1.6), and the socket can be changed later on a new slot board without a new main board.

  python3 hardware/slot/gen.py            # slot.kicad_sch
  python3 hardware/slot/gen.py --pcb      # also slot.kicad_pcb (refuses to overwrite one without --force)

J1: Samtec HSEC8-120-01-L-RA (Rev 0; -S on the final board), the mouth at the board's front edge (overhanging it by
0.30 mm, as Samtec's layout has it). J2: the 40 castellations, one per socket pin, pin for pin, so the main board's
J9 (footprint almanac:SlotBoard_Land_40) carries the same signals as the socket. 30 x 15 mm, 2 layers, 1.0 mm thick.
Untested: placement only, not routed (the socket's 0.8 mm pads fan out to vias, then to the edge).
"""
import os
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
sys.path.insert(0, os.path.join(HERE, "..", "rev0"))
from kisch import Sheet, stock, uid  # noqa: E402
from footprints import SLOT_W, SLOT_D  # noqa: E402

PROJECT = "slot"
DATE = "2026-12-25"
ROOT_UUID = uid(PROJECT, "root")
LIB = os.path.join(HERE, "..", "rev0", "almanac.pretty")

# docs/expansion.md: the slot's pins. 17 is EXP_GPIO (not wired on Rev 0's main board), 25-38 reserved: all 40 are
# carried through, so a later main board can use them with this slot board.
NETS = {1: "GND", 2: "GND", 3: "VBAT", 4: "VBAT", 5: "EXP_3V3", 6: "EXP_3V3", 7: "GND", 8: "GND", 9: "X_SDA",
        10: "X_SCL", 11: "X_INT", 12: "X_DET", 13: "GND", 14: "GND", 15: "X_TX", 16: "X_RX", 17: "X_GPIO",
        18: "X_CS", 19: "GND", 20: "GND", 21: "X_SCK", 22: "X_MOSI", 23: "X_MISO", 24: "GND",
        **{n: f"RSV{n}" for n in range(25, 39)}, 39: "GND", 40: "GND"}


def schematic():
    s = Sheet("root", PROJECT, "/" + ROOT_UUID, title="Almanac slot board (the cartridge socket)", page=1)
    s.uuid = ROOT_UUID
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Soldered to the main board's J9 by its castellated edge (hardware/slot/README.md)",
                  "Draft: not reviewed, not ordered"]
    J = "Connector_Generic:Conn_02x20_Odd_Even"
    s.use(J, stock("Connector_Generic", "Conn_02x20_Odd_Even"))
    j1, j2 = (101.6, 101.6), (203.2, 101.6)
    s.symbol(J, "J1", "cartridge socket", j1, footprint="almanac:Samtec_HSEC8-120-01-x-RA",
             props={"MPN": "HSEC8-120-01-L-RA-TR", "LCSC": "C4808067", "Fit": "hand",
                    "Note": "final board: HSEC8-120-01-S-RA (30 u-inch gold); pin order in docs/expansion.md"},
             ref_at=(j1[0] + 1.27, j1[1] - 27.94), val_at=(j1[0] + 1.27, j1[1] + 27.94))
    s.symbol(J, "J2", "castellations", j2, footprint="almanac:SlotBoard_Castellated_40", in_bom=False,
             props={"Note": "the board's own edge: soldered to the main board's J9 (almanac:SlotBoard_Land_40)"},
             ref_at=(j2[0] + 1.27, j2[1] - 27.94), val_at=(j2[0] + 1.27, j2[1] + 27.94))
    for at in (j1, j2):
        for n, net in NETS.items():
            s.term(J, at, str(n), "label", net, length=7.62)
    s.text("Each socket pin goes to its own castellation (J1 pin n = J2 pin n). Reserved pins 25-38 and EXP_GPIO (17)\n"
           "are carried through. Board: 30 x 15 mm, 2 layers, 1.0 mm, castellated holes on three edges; the socket's\n"
           "mouth overhangs the front edge by 0.30 mm. On the main board this lifts the cartridge's centre line to\n"
           "4.0 mm (Samtec: 3.00 mm above the socket's seat, plus this board).", (63.5, 152.4))
    s.write(os.path.join(HERE, "slot.kicad_sch"), root=True)
    pro = os.path.join(HERE, "slot.kicad_pro")
    if not os.path.exists(pro):
        with open(pro, "w") as f:
            f.write('{\n  "meta": { "filename": "slot.kicad_pro", "version": 3 },\n'
                    '  "sheets": [],\n  "text_variables": {}\n}\n')
    with open(os.path.join(HERE, "fp-lib-table"), "w") as f:
        f.write('(fp_lib_table\n  (version 7)\n  (lib (name "almanac") (type "KiCad") (uri "${KIPRJMOD}/../rev0/'
                'almanac.pretty") (options "") (descr "Almanac\'s own footprints (rev0/footprints.py)"))\n)\n')


def board():
    import pcbnew
    pcb = os.path.join(HERE, "slot.kicad_pcb")
    if os.path.exists(pcb) and "--force" not in sys.argv:
        sys.exit("slot.kicad_pcb exists: it is the source now (use --force to start again)")
    out = os.path.join(tempfile.mkdtemp(), "slot.net.xml")
    subprocess.run(["kicad-cli", "sch", "export", "netlist", "--format", "kicadxml", "-o", out,
                    os.path.join(HERE, "slot.kicad_sch")], check=True, capture_output=True)
    root = ET.parse(out).getroot()
    mm = pcbnew.FromMM
    O = (100.0, 100.0)  # the board's mouth edge centre on KiCad's page
    pt = lambda x, y: pcbnew.VECTOR2I(mm(O[0] + x), mm(O[1] + y))
    b = pcbnew.NewBoard(pcb)
    b.GetDesignSettings().SetBoardThickness(mm(1.0))
    corners = [(-SLOT_W / 2, 0), (SLOT_W / 2, 0), (SLOT_W / 2, SLOT_D), (-SLOT_W / 2, SLOT_D)]
    for i in range(4):
        sh = pcbnew.PCB_SHAPE(b, pcbnew.SHAPE_T_SEGMENT)
        sh.SetStart(pt(*corners[i])); sh.SetEnd(pt(*corners[(i + 1) % 4]))
        sh.SetLayer(pcbnew.Edge_Cuts); sh.SetWidth(mm(0.1)); b.Add(sh)
    nets, pins = {}, {}
    for n in root.iter("net"):
        ni = pcbnew.NETINFO_ITEM(b, n.get("name")); b.Add(ni); nets[n.get("name")] = ni
        for node in n.iter("node"):
            pins[(node.get("ref"), node.get("pin"))] = n.get("name")
    for c in root.iter("comp"):
        ref, fpid = c.get("ref"), c.findtext("footprint")
        name = fpid.split(":")[1]
        fp = pcbnew.FootprintLoad(LIB, name)
        fp.SetFPID(pcbnew.LIB_ID("almanac", name))
        fp.SetReference(ref); fp.SetValue(c.findtext("value") or "")
        sp = c.find("sheetpath")
        fp.SetPath(pcbnew.KIID_PATH(sp.get("tstamps") + c.findtext("tstamps")))
        for p in fp.Pads():
            net = pins.get((ref, p.GetNumber()))
            if net:
                p.SetNet(nets[net])
        fp.SetPosition(pt(0, 0))
        b.Add(fp)
    t = pcbnew.PCB_TEXT(b)
    t.SetText("Almanac slot board 0.1"); t.SetLayer(pcbnew.B_SilkS); t.SetPosition(pt(0, 6.0)); t.SetMirrored(True)
    t.SetTextSize(pcbnew.VECTOR2I(mm(1.0), mm(1.0))); t.SetTextThickness(mm(0.15)); b.Add(t)
    b.Save(pcb)
    print("wrote", pcb)


if __name__ == "__main__":
    schematic()
    print("wrote", os.path.join(HERE, "slot.kicad_sch"))
    if "--pcb" in sys.argv:
        board()
