#!/usr/bin/env python3
"""near.py: move parts (decoupling caps, inductors) next to the pin they serve.

  python3 hardware/tools/near.py board.kicad_pcb PART=REF.PAD [PART=REF.PAD ...] [--radius MM] [--gap MM]
                                 [--dry-run]

For each PART, in the order given (most important first): every spot on a 0.1 mm grid within --radius (default 6 mm)
of pad REF.PAD, at 0/90/180/270 degrees, on the part's own side. A spot is allowed when the part's courtyard keeps
--gap (default 0.1 mm) from every other courtyard on that side and from every hole and through-hole pad, stays
inside the board outline (its pads 0.5 mm from the edge) and out of rule areas that forbid footprints or pads. Of the
allowed spots the one with the shortest distance from PART's pad on REF.PAD's net to REF.PAD wins (its other pad,
usually GND, a little further away is preferred: so the cap sits across the pin, not along it). Tracks and vias
are ignored: re-route after. Prints each part's old and new distance.
"""
import math
import os
import sys

import pcbnew

F = pcbnew.FromMM


def main():
    a = sys.argv[1:]
    pcb = a[0]

    def opt(name, d):
        return float(a[a.index(name) + 1]) if name in a else d
    radius, gap = F(opt("--radius", 6)), F(opt("--gap", 0.1))
    jobs = [x.split("=") for x in a[1:] if "=" in x]
    b = pcbnew.LoadBoard(pcb)
    outline = pcbnew.SHAPE_POLY_SET()
    b.GetBoardPolygonOutlines(outline, False)
    edge_in = pcbnew.SHAPE_POLY_SET(outline)
    edge_in.Deflate(F(0.5), pcbnew.CORNER_STRATEGY_ROUND_ALL_CORNERS, F(0.01))
    keep = [z for z in b.Zones() if z.GetIsRuleArea() and (z.GetDoNotAllowFootprints() or z.GetDoNotAllowPads())]

    def court(fp):
        fp.BuildCourtyardCaches()
        lay = pcbnew.F_CrtYd if fp.GetLayer() == pcbnew.F_Cu else pcbnew.B_CrtYd
        c = pcbnew.SHAPE_POLY_SET(fp.GetCourtyard(lay))
        if c.OutlineCount() == 0:
            bb = fp.GetBoundingBox(False)
            c.NewOutline()
            for x, y in ((bb.GetX(), bb.GetY()), (bb.GetRight(), bb.GetY()), (bb.GetRight(), bb.GetBottom()),
                         (bb.GetX(), bb.GetBottom())):
                c.Append(x, y)
        return c

    for part, anchor in jobs:
        fp = b.FindFootprintByReference(part)
        aref, apad = anchor.split(".")
        ap = b.FindFootprintByReference(aref).FindPadByNumber(apad)
        net = ap.GetNetname()
        side = fp.GetLayer()
        others = [(g, court(g)) for g in b.GetFootprints() if g is not fp and g.GetLayer() == side]
        holes = []
        for g in b.GetFootprints():
            if g is fp:
                continue
            for p in g.Pads():
                if p.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH):
                    holes.append(p)
        mine = [p for p in fp.Pads() if p.GetNetname() == net]
        if not mine:
            print(f"{part}: no pad on {net}", flush=True)
            continue
        old_pos, old_ang = fp.GetPosition(), fp.GetOrientationDegrees()
        old_d = min((p.GetPosition() - ap.GetPosition()).EuclideanNorm() for p in mine) / 1e6
        c0 = ap.GetPosition()
        cands = []
        step = F(0.1)
        n = int(radius // step)
        for ang in (0, 90, 180, 270):
            fp.SetOrientationDegrees(ang)
            fp.SetPosition(c0)
            # pad offsets relative to the footprint origin at this angle
            offs = [(p.GetPosition() - c0, p.GetNetname() == net) for p in fp.Pads()]
            for i in range(-n, n + 1):
                for j in range(-n, n + 1):
                    dx, dy = i * step, j * step
                    if dx * dx + dy * dy > radius * radius:
                        continue
                    dn = min(math.hypot(o.x + dx, o.y + dy) for o, m in offs if m)
                    do = max((math.hypot(o.x + dx, o.y + dy) for o, m in offs if not m), default=dn)
                    cands.append((dn - 0.2 * min(do - dn, F(1.0)), ang, dx, dy, dn))
        cands.sort()
        done = None
        for score, ang, dx, dy, dn in cands:
            fp.SetOrientationDegrees(ang)
            fp.SetPosition(pcbnew.VECTOR2I(int(c0.x + dx), int(c0.y + dy)))
            c = court(fp)
            bb = c.BBox()
            bad = False
            for p in fp.Pads():
                if not edge_in.Contains(p.GetPosition()):
                    bad = True
                    break
            if bad:
                continue
            for x, y in ((bb.GetX(), bb.GetY()), (bb.GetRight(), bb.GetY()), (bb.GetX(), bb.GetBottom()),
                         (bb.GetRight(), bb.GetBottom())):
                if not outline.Contains(pcbnew.VECTOR2I(x, y)):
                    bad = True
                    break
            if bad:
                continue
            big = pcbnew.BOX2I(bb.GetPosition(), bb.GetSize())
            big.Inflate(gap)
            for g, gc in others:
                if gc.BBox().Intersects(big) and c.Collide(gc, gap):
                    bad = True
                    break
            if bad:
                continue
            for p in holes:
                if p.GetBoundingBox().Intersects(big) and c.Collide(p.GetEffectiveHoleShape(), gap):
                    bad = True
                    break
            if bad:
                continue
            for z in keep:
                if z.GetBoundingBox().Intersects(bb) and z.IsOnLayer(side) and \
                        c.Collide(z.Outline(), 0):
                    bad = True
                    break
            if bad:
                continue
            done = (ang, dn)
            break
        if done is None:
            fp.SetPosition(old_pos)
            fp.SetOrientationDegrees(old_ang)
            print(f"{part}: no spot within {radius / 1e6:.1f} mm of {anchor}; stays ({old_d:.1f} mm)", flush=True)
        else:
            p = fp.GetPosition()
            print(f"{part} -> {anchor} ({net.split('/')[-1]}): {old_d:.1f} -> {done[1] / 1e6:.1f} mm at "
                  f"({p.x / 1e6:.2f}, {p.y / 1e6:.2f}) {done[0]} deg", flush=True)
    if "--dry-run" not in a:
        b.Save(pcb)
    os._exit(0)


if __name__ == "__main__":
    main()
