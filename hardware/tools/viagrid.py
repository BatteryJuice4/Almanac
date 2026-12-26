#!/usr/bin/env python3
"""viagrid.py: ground stitching vias on a grid, for a board of any layer count (stitch.py is for 2 layers).

  python3 hardware/tools/viagrid.py board.kicad_pcb [--net GND] [--grid MM] [--ep REF ...]

Fills the net's zones keeping every piece, then puts a via (0.6/0.3 mm) at each grid point where the outer layers'
pours both contain it and nothing else is in the way on any copper layer: other nets' pads, tracks and vias plus the
clearance, the board edge, keep-outs, and 0.25 mm between holes. Then refills with unconnected pieces removed: each
outer pour piece with a via is joined to the inner plane. Run after route.py and pour.py. --ep REF...: also thermal
vias (0.3 mm drill, 1.0 mm apart) inside those parts' exposed ground pads, with the same checks.
"""
import json
import os
import sys

import pcbnew

F = pcbnew.FromMM


def main():
    a = sys.argv[1:]
    pcb = a[0]
    net = a[a.index("--net") + 1] if "--net" in a else "GND"
    grid = F(float(a[a.index("--grid") + 1])) if "--grid" in a else F(3)
    b = pcbnew.LoadBoard(pcb)
    gnd = b.FindNet(net)
    pro = json.load(open(os.path.splitext(pcb)[0] + ".kicad_pro"))
    clr = F(max(c["clearance"] for c in pro["net_settings"]["classes"]))
    r, drill, hole_gap = F(0.3), F(0.3), F(0.25)
    edge_clr = b.GetDesignSettings().m_CopperEdgeClearance
    cu = list(b.GetEnabledLayers().CuStack())
    zones = [z for z in b.Zones() if not z.GetIsRuleArea() and z.GetNetCode() == gnd.GetNetCode()]
    for z in zones:
        z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_NEVER)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    outer = {L: [z for z in zones if z.IsOnLayer(L)] for L in (pcbnew.F_Cu, pcbnew.B_Cu)}
    items = list(b.GetTracks()) + [p for fp in b.GetFootprints() for p in fp.Pads()]
    cell = F(2)
    buckets = {}
    for i in items:
        if i.GetNetCode() == gnd.GetNetCode() and i.Type() != pcbnew.PCB_VIA_T:
            continue
        bb = i.GetBoundingBox()
        for cx in range((bb.GetX() - F(1)) // cell, (bb.GetRight() + F(1)) // cell + 1):
            for cy in range((bb.GetY() - F(1)) // cell, (bb.GetBottom() + F(1)) // cell + 1):
                buckets.setdefault((cx, cy), []).append(i)
    keepouts = [z for z in b.Zones() if z.GetIsRuleArea() and (z.GetDoNotAllowVias() or z.GetDoNotAllowTracks())]
    for fp in b.GetFootprints():
        keepouts += [z for z in fp.Zones() if z.GetIsRuleArea() and (z.GetDoNotAllowVias() or z.GetDoNotAllowTracks())]
    edges = [d for d in b.GetDrawings() if d.GetLayer() == pcbnew.Edge_Cuts]
    added = []

    def ok(p, in_pad=False):
        for L, zs in ([] if in_pad else outer.items()):
            if not any(z.GetFilledPolysList(L).Contains(p) for z in zs):
                return False
        c = pcbnew.SHAPE_CIRCLE(p, int(r))
        if any(e.GetEffectiveShape().Collide(c, int(edge_clr)) for e in edges):
            return False
        if any(z.Outline().Collide(p, int(r + clr)) for z in keepouts):
            return False
        near = buckets.get((p.x // cell, p.y // cell), [])
        for i in near:
            hole = i.GetDrillValue() / 2 if i.Type() == pcbnew.PCB_VIA_T else \
                (max(i.GetDrillSize().x, i.GetDrillSize().y) / 2 if isinstance(i, pcbnew.PAD) else 0)
            if hole and (i.GetPosition() - p).EuclideanNorm() < drill / 2 + hole + hole_gap:
                return False
            if i.GetNetCode() == gnd.GetNetCode():
                continue
            for L in cu:
                if i.IsOnLayer(L) and i.GetEffectiveShape(L).Collide(c, int(clr)):
                    return False
        for q in added:
            if (q - p).EuclideanNorm() < drill + hole_gap:
                return False
        return True

    bb = b.GetBoardEdgesBoundingBox()
    y = bb.GetY() + grid // 2
    while y < bb.GetBottom():
        x = bb.GetX() + grid // 2
        while x < bb.GetRight():
            p = pcbnew.VECTOR2I(int(x), int(y))
            if ok(p):
                v = pcbnew.PCB_VIA(b); v.SetPosition(p); v.SetDrill(int(drill)); v.SetWidth(pcbnew.F_Cu, int(2 * r))
                v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); v.SetNet(gnd); b.Add(v)
                added.append(p)
            x += grid
        y += grid
    eps = 0
    refs = a[a.index("--ep") + 1:] if "--ep" in a else []
    refs = refs[:next((k for k, x in enumerate(refs) if x.startswith("--")), len(refs))]
    for ref in refs:
        fp = b.FindFootprintByReference(ref)
        for pad in fp.Pads():
            if pad.GetNetCode() != gnd.GetNetCode() or pad.GetDrillSize().x or pad.GetSize().x * pad.GetSize().y < F(2) * F(1):
                continue
            sh = pad.GetEffectiveShape(pcbnew.F_Cu)
            pb = pad.GetBoundingBox()
            step = F(1.0)
            nx, ny = max(1, (pb.GetWidth() - F(0.6)) // step + 1), max(1, (pb.GetHeight() - F(0.6)) // step + 1)
            ox = pad.GetPosition().x - (nx - 1) * step // 2
            oy = pad.GetPosition().y - (ny - 1) * step // 2
            for ix in range(nx):
                for iy in range(ny):
                    p = pcbnew.VECTOR2I(int(ox + ix * step), int(oy + iy * step))
                    inside = sh.Collide(p, 0) and all(sh.Collide(p + pcbnew.VECTOR2I(dx, dy), 0)
                                                      for dx, dy in ((r, 0), (-r, 0), (0, r), (0, -r)))
                    if inside and ok(p, True):
                        v = pcbnew.PCB_VIA(b); v.SetPosition(p); v.SetDrill(int(drill))
                        v.SetWidth(pcbnew.F_Cu, int(2 * r)); v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); v.SetNet(gnd)
                        b.Add(v); added.append(p); eps += 1
    for z in zones:
        z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    b.Save(pcb)
    print(f"{len(added) - eps} stitching vias on a {pcbnew.ToMM(grid)} mm grid, {eps} thermal vias")


if __name__ == "__main__":
    main()
