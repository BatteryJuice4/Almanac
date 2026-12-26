#!/usr/bin/env python3
"""pour.py: a ground pour on both copper layers of a board, filled (after route.py).

  python3 hardware/tools/pour.py hardware/rev0/rev0.kicad_pcb [--net GND]

Replaces any earlier pour of that net made by this script (zones named "pour <net>"). The pour covers the board's
outline; KiCad keeps it the edge clearance away from the edge and out of rule areas that forbid copper (the RM2
antenna). Thermal reliefs on pads (0.2 mm gap, 0.25 mm spokes), 0.2 mm clearance, 0.15 mm minimum width.
"""
import sys

import pcbnew


def main():
    pcb = sys.argv[1]
    net = sys.argv[sys.argv.index("--net") + 1] if "--net" in sys.argv else "GND"
    b = pcbnew.LoadBoard(pcb)
    ni = b.FindNet(net) or b.FindNet("/" + net)
    if ni is None:
        sys.exit(f"no net {net}")
    name = f"pour {net}"
    for z in list(b.Zones()):
        if z.GetZoneName() == name:
            b.Remove(z)
    bb = b.GetBoardEdgesBoundingBox()
    for layer in (pcbnew.F_Cu, pcbnew.B_Cu):
        z = pcbnew.ZONE(b)
        z.SetLayer(layer); z.SetNet(ni); z.SetZoneName(name)
        # the board's own clearance and small spokes, so the pour reaches pins at 0.5-0.65 mm pitch (KiCad's
        # default 0.5 mm spokes and gap never fit between them)
        z.SetLocalClearance(pcbnew.FromMM(0.2)); z.SetMinThickness(pcbnew.FromMM(0.15))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
        z.SetThermalReliefGap(pcbnew.FromMM(0.2)); z.SetThermalReliefSpokeWidth(pcbnew.FromMM(0.25))
        z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
        ol = z.Outline(); ol.NewOutline()
        for x, y in ((bb.GetX(), bb.GetY()), (bb.GetRight(), bb.GetY()), (bb.GetRight(), bb.GetBottom()),
                     (bb.GetX(), bb.GetBottom())):
            ol.Append(x, y)
        b.Add(z)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    b.Save(pcb)
    print(f"poured {net} on F.Cu and B.Cu of {pcb}")


if __name__ == "__main__":
    main()
