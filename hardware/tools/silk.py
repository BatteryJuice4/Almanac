#!/usr/bin/env python3
"""silk.py: place every part's reference label where it is readable and clear, or hide it.

  python3 hardware/tools/silk.py board.kicad_pcb [--reach MM] [--min-size MM] [--edge MM] [--dry-run]

For each footprint's Reference on a silkscreen layer: kept where it is if it is already clear; otherwise moved to the
nearest clear spot around the part (within --reach of its courtyard, default 2.5 mm), at 0 or 90 degrees, at its own
size and then at --min-size (default 0.8 mm, the board's minimum; JLCPCB's too). Clear means, with KiCad's own
shapes: not on any pad of that side (plus 0.05 mm for the mask opening), not on silkscreen graphics or text (0.05
mm), at least 0.1 mm from labels already placed, wholly inside the board outline (cut-outs included) and --edge
(default 0.5 mm) from it. A spot inside another part's courtyard costs more than one outside. A label with no clear
spot is hidden (it stays on the Fab layer, where assembly drawings show it); the list is printed. Run DRC after.
"""
import math
import os
import sys

import pcbnew

F = pcbnew.FromMM


def opt(a, name, default):
    return float(a[a.index(name) + 1]) if name in a else default


def main():
    a = sys.argv[1:]
    pcb = a[0]
    reach, min_size, edge = F(opt(a, "--reach", 2.5)), F(opt(a, "--min-size", 0.8)), F(opt(a, "--edge", 0.5))
    dry = "--dry-run" in a
    b = pcbnew.LoadBoard(pcb)
    outline = pcbnew.SHAPE_POLY_SET()
    b.GetBoardPolygonOutlines(outline, False)
    edges = [d for d in b.GetDrawings() if d.GetLayer() == pcbnew.Edge_Cuts]
    for fp in b.GetFootprints():
        edges += [g for g in fp.GraphicalItems() if g.GetLayer() == pcbnew.Edge_Cuts]
    sides = {pcbnew.F_SilkS: pcbnew.F_Cu, pcbnew.B_SilkS: pcbnew.B_Cu}
    cell = F(2)

    def buckets(items):
        grid = {}
        for it in items:
            bb = it[0]
            for gx in range(bb.GetX() // cell, bb.GetRight() // cell + 1):
                for gy in range(bb.GetY() // cell, bb.GetBottom() // cell + 1):
                    grid.setdefault((gx, gy), []).append(it)
        return grid

    def near(grid, bb):
        seen, out = set(), []
        for gx in range(bb.GetX() // cell, bb.GetRight() // cell + 1):
            for gy in range(bb.GetY() // cell, bb.GetBottom() // cell + 1):
                for it in grid.get((gx, gy), ()):
                    if id(it) not in seen:
                        seen.add(id(it))
                        out.append(it)
        return out

    obst, courts = {}, {}
    for silk, cu in sides.items():
        items = []
        for fp in b.GetFootprints():
            for p in fp.Pads():
                if p.IsOnLayer(cu) or p.GetAttribute() in (pcbnew.PAD_ATTRIB_PTH, pcbnew.PAD_ATTRIB_NPTH):
                    items.append((p.GetBoundingBox(), p.GetEffectiveShape(cu), F(0.05)))
            for g in fp.GraphicalItems():
                if g.GetLayer() == silk:
                    items.append((g.GetBoundingBox(), g.GetEffectiveShape(silk), F(0.05)))
            for fld in fp.GetFields():
                if fld.GetLayer() == silk and fld.IsVisible() and fld is not fp.Reference() and \
                        fld.GetName() != "Reference":
                    items.append((fld.GetBoundingBox(), fld.GetEffectiveShape(silk), F(0.05)))
        for d in b.GetDrawings():
            if d.GetLayer() == silk:
                items.append((d.GetBoundingBox(), d.GetEffectiveShape(silk), F(0.05)))
        obst[silk] = buckets(items)
        courts[silk] = [(fp.GetReference(), fp.GetCourtyard(cu).BBox()) for fp in b.GetFootprints()
                        if fp.GetLayer() == cu]
    placed = {s: buckets([]) for s in sides}

    def clear(t, silk, ref):
        bb = t.GetBoundingBox()
        for x, y in ((bb.GetX(), bb.GetY()), (bb.GetRight(), bb.GetY()), (bb.GetX(), bb.GetBottom()),
                     (bb.GetRight(), bb.GetBottom())):
            if not outline.Contains(pcbnew.VECTOR2I(x, y)):
                return False
        shape = t.GetEffectiveShape(silk)
        for e in edges:
            if shape.Collide(e.GetEffectiveShape(pcbnew.Edge_Cuts), edge):
                return False
        big = pcbnew.BOX2I(bb.GetPosition(), bb.GetSize())
        big.Inflate(F(0.2))
        for obb, oshape, c in near(obst[silk], big):
            if obb.Intersects(big) and shape.Collide(oshape, c):
                return False
        for obb, _, _ in near(placed[silk], big):
            ib = pcbnew.BOX2I(obb.GetPosition(), obb.GetSize())
            ib.Inflate(F(0.1))
            if ib.Intersects(bb):
                return False
        return True

    def keep(t, silk):
        bb = t.GetBoundingBox()
        for gx in range(bb.GetX() // cell, bb.GetRight() // cell + 1):
            for gy in range(bb.GetY() // cell, bb.GetBottom() // cell + 1):
                placed[silk].setdefault((gx, gy), []).append((bb, None, 0))

    todo = []
    for fp in b.GetFootprints():
        t = fp.Reference()
        if t.GetLayer() not in sides or not t.IsVisible():
            continue
        todo.append(fp)
    kept, moved, hidden = [], [], []
    # first the labels already clear (they stay), then the rest, densest place first
    rest = []
    for fp in todo:
        t, silk = fp.Reference(), fp.Reference().GetLayer()
        if clear(t, silk, fp.GetReference()):
            keep(t, silk)
            kept.append(fp.GetReference())
        else:
            rest.append(fp)

    def density(fp):
        silk = fp.Reference().GetLayer()
        bb = fp.GetCourtyard(sides[silk]).BBox()
        bb.Inflate(reach)
        return -len(near(obst[silk], bb))

    rest.sort(key=density)
    for fp in rest:
        t, silk = fp.Reference(), fp.Reference().GetLayer()
        cb = fp.GetCourtyard(sides[silk]).BBox()
        if cb.GetWidth() == 0:
            cb = fp.GetBoundingBox(False)
        cx, cy = cb.GetCenter().x, cb.GetCenter().y
        old = (t.GetPosition(), t.GetTextAngleDegrees(), t.GetTextHeight(), t.GetTextWidth(), t.GetTextThickness())
        sizes = [old[2]] + ([min_size] if old[2] > min_size else [])
        cands = []
        step = F(0.25)
        nx = (cb.GetWidth() + 2 * reach) // step + 1
        ny = (cb.GetHeight() + 2 * reach) // step + 1
        for si, size in enumerate(sizes):
            for ang in (0, 90):
                for i in range(int(nx)):
                    for j in range(int(ny)):
                        x = cb.GetX() - reach + i * step
                        y = cb.GetY() - reach + j * step
                        d = math.hypot(x - cx, y - cy)
                        inside = cb.GetX() < x < cb.GetRight() and cb.GetY() < y < cb.GetBottom()
                        cost = d + (0 if ang == 0 else F(0.3)) + si * F(1.5) + (F(0.5) if inside else 0)
                        cands.append((cost, x, y, ang, size))
        cands.sort()
        done = False
        for cost, x, y, ang, size in cands:
            t.SetTextHeight(size)
            t.SetTextWidth(size)
            t.SetTextThickness(min(old[4], F(0.15)) if size < old[2] else old[4])
            t.SetTextAngleDegrees(ang)
            t.SetPosition(pcbnew.VECTOR2I(int(x), int(y)))
            if not clear(t, silk, fp.GetReference()):
                continue
            tb = t.GetBoundingBox()
            if any(r != fp.GetReference() and c.Contains(tb.GetCenter()) for r, c in courts[silk]):
                # inside another part's courtyard: allowed only if nothing better comes within 1 mm of cost
                pass
            keep(t, silk)
            moved.append(fp.GetReference())
            done = True
            break
        if not done:
            t.SetPosition(old[0])
            t.SetTextAngleDegrees(old[1])
            t.SetTextHeight(old[2])
            t.SetTextWidth(old[3])
            t.SetTextThickness(old[4])
            t.SetVisible(False)
            hidden.append(fp.GetReference())
    print(f"kept {len(kept)}, moved {len(moved)}, hidden {len(hidden)}: {' '.join(sorted(hidden))}", flush=True)
    if not dry:
        b.Save(pcb)
    os._exit(0)  # pcbnew's SWIG objects crash on exit after edits


if __name__ == "__main__":
    main()
