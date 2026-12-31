#!/usr/bin/env python3
"""Rev 1: two boards on one panel for JLCPCB (user, 2026-12-30), made with KiKit from rev1.kicad_pcb.

    KK=~/.local/share/kikit-venv                      # once: KiKit (MIT, a tool only: nothing of it goes on the board)
    python3 -m venv --system-site-packages $KK && $KK/bin/pip install kikit       # about 120 MB; KiKit 1.8.1 tested
    $KK/bin/python3 hardware/rev1/panel.py [out_dir]  # default: hardware/rev1/fab/panel

Run it on the finished board, before the fab outputs (gerbers, BOM, CPL from the panel). rev1.kicad_pcb is never
changed: the tab markers go on a copy.

The panel: the two boards side by side, 8 mm apart, a 5 mm rail top and bottom 3 mm off the boards, three tooling
holes and three fiducials on the rails, joined by 3 mm mouse-bite tabs at chosen places. Parts hang over three edges
(place.py, mech.py): the wheel 4.4 mm out of the left edge (the right board's sits in the 8 mm gap, the left board's
past the panel's side), the USB-C and the jack 2 mm out of the bottom, the infrared parts up to 1.3 mm out of the
top. Tabs stay clear of them, of the card socket's mouth and the IR LED's lens on the top edge, and of the side keys'
plungers on the right edge. Each board carries every tab; a tab that meets nothing (the panel's open sides) is left
out by KiKit.
"""
import os
import shutil
import subprocess
import sys
import tempfile

import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mech as M  # noqa: E402

try:
    import kikit
except ImportError:
    sys.exit("KiKit not found: run this with KiKit's python (see the top of panel.py)")

W, H = M.BOARD["w"], M.BOARD["h"]
OX, OY = 100.0, 100.0                       # the board's top-left corner in rev1.kicad_pcb (place.py)
OUT = 0.1                                   # KiKit: a tab marker sits just outside the edge, pointing at it
TAB_W = "3mm"

# (edge, place along it) for each tab, in mm from the board's top-left corner seen from the front
TABS = [
    # top: the card socket's mouth is x 6-22, the IrDA part 34.8-45.2, the IR LED's lens at 52, the receiver 56.3-63.7
    ("top", 28.0), ("top", 70.0),
    # bottom: the jack x 5-15, the USB-C and its tab 34-46, the corner holes at 3.5 and 76.5
    ("bottom", 25.0), ("bottom", 56.0), ("bottom", 69.0),
    # right (to the other board): the side keys y 42-71, the antenna's keep-out to y 87
    ("right", 12.0), ("right", 95.0), ("right", 114.0),
    # left (from the other board): the wheel y 22.6-37.4
    ("left", 12.0), ("left", 95.0), ("left", 114.0),
]
ANGLE = {"right": 180, "top": 270, "left": 0, "bottom": 90}   # KiKit: direction (cos a, -sin a), into the board

CONFIG = """{
  "layout": {"type": "grid", "rows": 1, "cols": 2, "hspace": "8mm", "vspace": "3mm"},
  "source": {"type": "auto", "tolerance": "5mm"},
  "tabs": {"type": "annotation"},
  "cuts": {"type": "mousebites", "drill": "0.5mm", "spacing": "0.8mm", "offset": "0.2mm", "prolong": "0.5mm"},
  "framing": {"type": "railstb", "width": "5mm", "space": "3mm"},
  "tooling": {"type": "3hole", "hoffset": "2.5mm", "voffset": "2.5mm", "size": "1.152mm"},
  "fiducials": {"type": "3fid", "hoffset": "6mm", "voffset": "2.5mm", "coppersize": "1mm", "opening": "2mm"},
  "text": {"type": "simple", "text": "Almanac Rev 1 x2  JLCJLCJLCJLC", "anchor": "mt", "voffset": "2.5mm",
           "hjustify": "center", "vjustify": "center"},
  "post": {"millradius": "1mm"}
}
"""


def tab_at(edge, s):
    if edge == "top":
        return s, -OUT
    if edge == "bottom":
        return s, H + OUT
    if edge == "left":
        return -OUT, s
    return W + OUT, s


def main():
    out_dir = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(HERE, "fab", "panel")
    os.makedirs(out_dir, exist_ok=True)
    tmp = tempfile.mkdtemp()
    for ext in ("kicad_pcb", "kicad_pro", "kicad_dru"):
        shutil.copy(os.path.join(HERE, f"rev1.{ext}"), os.path.join(tmp, f"rev1.{ext}"))
    src = os.path.join(tmp, "rev1.kicad_pcb")
    board = pcbnew.LoadBoard(src)
    lib = os.path.join(os.path.dirname(kikit.__file__), "resources", "kikit.pretty")
    for i, (edge, s) in enumerate(TABS):
        fp = pcbnew.FootprintLoad(lib, "Tab")
        fp.SetFPID(pcbnew.LIB_ID("kikit", "Tab"))
        fp.SetReference(f"KK{i + 1}")
        x, y = tab_at(edge, s)
        fp.SetPosition(pcbnew.VECTOR2I(pcbnew.FromMM(OX + x), pcbnew.FromMM(OY + y)))
        fp.SetOrientationDegrees(ANGLE[edge])
        for t in fp.GraphicalItems():                      # the width KiKit reads from the marker's text
            if isinstance(t, pcbnew.PCB_TEXT) and t.GetText().startswith("KIKIT:"):
                t.SetText(f"KIKIT: width: {TAB_W}")
        board.Add(fp)
    pcbnew.SaveBoard(src, board)
    cfg = os.path.join(tmp, "panel.json")
    with open(cfg, "w") as f:
        f.write(CONFIG)
    out = os.path.join(out_dir, "rev1-panel.kicad_pcb")
    subprocess.run([sys.executable, "-m", "kikit.ui", "panelize", "-p", cfg, src, out], check=True)
    shutil.rmtree(tmp)
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
