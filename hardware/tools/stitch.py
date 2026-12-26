#!/usr/bin/env python3
"""Join cut-off pads of a poured net (GND) to the pour on the other layer with a via beside each.

    stitch.py board.kicad_pcb [--net GND] [--rounds N] [--grid MM] [--ep-vias] [--skip REF ...]

With --ep-vias, thermal vias inside every exposed pad of the net, except the parts named after --skip.

With --grid, first a via every MM millimetres wherever both layers are poured and there is room (this joins
the pieces a track run splits each pour into).

After pour.py, DRC lists the net's SMD pads that a track run cut off from the pour on their own layer.
For each, this looks around the pad for a spot where a 0.6/0.3 mm via, and a short track from the pad to
it, clear every other net's copper, every hole, the board edge and keep-out areas, and where the other
layer's pour is; puts them there, refills, and repeats (the refill can join or split pieces again).
What is still open at the end is listed for doing by hand.
"""
import json, math, os, subprocess, sys, tempfile
import pcbnew

F, MM = pcbnew.FromMM, pcbnew.ToMM
VIA_D, VIA_DRILL, LINK_W = F(0.6), F(0.3), F(0.25)


def open_pads(pcb, net):
    """Pads of `net` that DRC calls unconnected, by uuid."""
    out = os.path.join(tempfile.mkdtemp(), "drc.json")
    subprocess.run(["kicad-cli", "pcb", "drc", pcb, "--format", "json", "-o", out], capture_output=True)
    ids = set()
    for v in json.load(open(out)).get("unconnected_items", []):
        for i in v["items"]:
            if f"[{net}]" in i["description"] and "Pad" in i["description"]:
                ids.add(i["uuid"])
    return ids


def ground_groups(b, gnd, zones):
    """Which pieces of the pour are joined to the main body of the net (union-find over pour pieces, pads,
    tracks and vias). Returns (pieces, main) with pieces a list of (layer, outline) and main the set of their
    indices in the biggest group."""
    parent = {}

    def find(x):
        parent.setdefault(x, x)
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    def join(x, y):
        parent[find(x)] = find(y)

    pieces = []
    for z in zones:
        for L in (pcbnew.F_Cu, pcbnew.B_Cu):
            if z.IsOnLayer(L):
                f = z.GetFilledPolysList(L)
                pieces += [(L, f.Outline(i)) for i in range(f.OutlineCount())]
    on = lambda L, q: [i for i, (pl, ol) in enumerate(pieces) if pl == L and ol.PointInside(q)]
    pads = [p for fp in b.GetFootprints() for p in fp.Pads() if p.GetNetCode() == gnd.GetNetCode()]
    for k, p in enumerate(pads):
        find(("pad", k))
        c, bx = p.GetPosition(), p.GetBoundingBox()
        hw, hh = bx.GetWidth() // 2, bx.GetHeight() // 2
        for L in (pcbnew.F_Cu, pcbnew.B_Cu):
            if p.IsOnLayer(L):
                for dx, dy in ((hw + F(0.1), 0), (-hw - F(0.1), 0), (0, hh + F(0.1)), (0, -hh - F(0.1)), (0, 0)):
                    for i in on(L, pcbnew.VECTOR2I(c.x + dx, c.y + dy)):
                        join(("pad", k), ("piece", i))
    ends = {}
    for k, t in enumerate(b.GetTracks()):
        if t.GetNetCode() != gnd.GetNetCode():
            continue
        find(("trk", k))
        if t.Type() == pcbnew.PCB_VIA_T:
            q = t.GetPosition()
            r = t.GetWidth(pcbnew.F_Cu) // 2 + F(0.1)   # past a thermal relief's gap, on a spoke
            pts = [q] + [pcbnew.VECTOR2I(q.x + dx, q.y + dy) for dx, dy in ((r, 0), (-r, 0), (0, r), (0, -r))]
            layers = (pcbnew.F_Cu, pcbnew.B_Cu)
        else:
            s, e = t.GetStart(), t.GetEnd()
            pts, layers = [s, e, pcbnew.VECTOR2I((s.x + e.x) // 2, (s.y + e.y) // 2)], (t.GetLayer(),)
        for q in pts[:1] if t.Type() == pcbnew.PCB_VIA_T else pts[:2]:
            j = ends.setdefault((q.x, q.y), ("trk", k))
            join(("trk", k), j)
        for L in layers:
            for q in pts:
                for i in on(L, q):
                    join(("trk", k), ("piece", i))
            for pk, p in enumerate(pads):
                if p.IsOnLayer(L) and any(p.HitTest(q) for q in pts[:2]):
                    join(("trk", k), ("pad", pk))
    groups = {}
    for i in range(len(pieces)):
        groups.setdefault(find(("piece", i)), set()).add(i)
    main = max(groups.values(), key=lambda g: sum(abs(pieces[i][1].Area()) for i in g)) if groups else set()
    return pieces, main


def main():
    args = sys.argv[1:]
    pcb = os.path.abspath(args[0])
    net = args[args.index("--net") + 1] if "--net" in args else "GND"
    rounds = int(args[args.index("--rounds") + 1]) if "--rounds" in args else 3
    grid = float(args[args.index("--grid") + 1]) if "--grid" in args else 0
    ep = "--ep-vias" in args
    skip = set()
    if "--skip" in args:
        for a in args[args.index("--skip") + 1:]:
            if a.startswith("--"):
                break
            skip.add(a)
    total = 0
    for rnd in range(rounds):
        want = open_pads(pcb, net)
        if not want and not (rnd == 0 and (grid or ep)):
            break
        b = pcbnew.LoadBoard(pcb)
        if rnd == 0 and grid:
            # fill keeping unconnected pieces, so the grid can find where both layers could be poured (the
            # pieces a via then joins stay when the pour is filled again normally below)
            for z in b.Zones():
                if not z.GetIsRuleArea() and z.GetNetname() == net:
                    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_NEVER)
            pcbnew.ZONE_FILLER(b).Fill(b.Zones())
        ds = b.GetDesignSettings()
        clr = max(ds.m_MinClearance, F(0.2))
        hole_gap = max(ds.m_HoleToHoleMin, F(0.25))
        edge = ds.m_CopperEdgeClearance
        bb = b.GetBoardEdgesBoundingBox()
        gnd = b.FindNet(net)
        zones = [z for z in b.Zones() if not z.GetIsRuleArea() and z.GetNetname() == net]
        # the board's keep-outs and the footprints' own (a microSD shell's, a module's antenna); a via is on every
        # layer, so a keep-out on either copper layer counts
        keepouts = [z for z in list(b.Zones()) + [z for fp in b.GetFootprints() for z in fp.Zones()]
                    if z.GetIsRuleArea() and (z.GetDoNotAllowVias() or z.GetDoNotAllowTracks())]
        hole_clr = max(ds.m_HoleClearance, F(0.25))

        # every other net's copper, per layer, and every hole, with bounding boxes for a quick first test
        obst = {pcbnew.F_Cu: [], pcbnew.B_Cu: []}
        holes = []
        for fp in b.GetFootprints():
            for p in fp.Pads():
                if p.GetDrillSize().x > 0:
                    holes.append((p.GetPosition(), max(p.GetDrillSize().x, p.GetDrillSize().y) // 2))
                if p.GetNetCode() == gnd.GetNetCode():
                    continue
                for L in obst:
                    if p.IsOnLayer(L):
                        obst[L].append((p.GetBoundingBox(), p.GetEffectiveShape(L)))
        for t in b.GetTracks():
            if t.Type() == pcbnew.PCB_VIA_T:
                holes.append((t.GetPosition(), t.GetDrillValue() // 2))
            if t.GetNetCode() == gnd.GetNetCode():
                continue
            for L in obst:
                if t.IsOnLayer(L):
                    obst[L].append((t.GetBoundingBox(), t.GetEffectiveShape(L)))

        # obstacles bucketed in 2 mm cells
        CELL = F(2)
        buckets = {L: {} for L in obst}
        for L in obst:
            for k, (ob, _) in enumerate(obst[L]):
                for cx in range(ob.GetX() // CELL, ob.GetRight() // CELL + 1):
                    for cy in range(ob.GetY() // CELL, ob.GetBottom() // CELL + 1):
                        buckets[L].setdefault((cx, cy), []).append(k)

        def clear(L, shape, x0, y0, x1, y1):
            m = clr + F(0.1)
            x0, y0, x1, y1 = int(x0 - m), int(y0 - m), int(x1 + m), int(y1 + m)
            box = pcbnew.BOX2I(pcbnew.VECTOR2I(x0, y0), pcbnew.VECTOR2L(x1 - x0, y1 - y0))
            seen = set()
            for cx in range(x0 // CELL, x1 // CELL + 1):
                for cy in range(y0 // CELL, y1 // CELL + 1):
                    for k in buckets[L].get((cx, cy), ()):
                        if k in seen:
                            continue
                        seen.add(k)
                        ob, sh = obst[L][k]
                        if ob.Intersects(box) and sh.Collide(shape, clr):
                            return False
            return True

        def spot_ok(p, pad_layer, q):
            r = VIA_D // 2
            if min(q.x - bb.GetX(), bb.GetRight() - q.x, q.y - bb.GetY(), bb.GetBottom() - q.y) < edge + r + F(0.05):
                return False
            ring = [q] + [pcbnew.VECTOR2I(int(q.x + (r + clr) * math.cos(k * math.pi / 4)),
                                          int(q.y + (r + clr) * math.sin(k * math.pi / 4))) for k in range(8)]
            if any(z.Outline().Contains(pt) for z in keepouts for pt in ring):
                return False
            # hole to hole, and the via's copper to any other hole
            if any(math.hypot(h.x - q.x, h.y - q.y) < hr + max(VIA_DRILL // 2 + hole_gap, r + hole_clr) for h, hr in holes):
                return False
            # the via must land in the pour of the other layer (a grid via: in both)
            need = [pcbnew.F_Cu, pcbnew.B_Cu] if p is None else [pcbnew.B_Cu if pad_layer == pcbnew.F_Cu else pcbnew.F_Cu]
            for other in need:
                if not any(z.IsOnLayer(other) and z.GetFilledPolysList(other).Contains(q) for z in zones):
                    return False
            for L in obst:
                if not clear(L, pcbnew.SHAPE_CIRCLE(q, r), q.x - r, q.y - r, q.x + r, q.y + r):
                    return False
            if p is None:
                return True
            c = p.GetPosition()
            seg = pcbnew.SHAPE_SEGMENT(c, q, LINK_W)
            w = LINK_W
            return clear(pad_layer, seg, min(c.x, q.x) - w, min(c.y, q.y) - w, max(c.x, q.x) + w, max(c.y, q.y) + w)

        def add_via(q):
            v = pcbnew.PCB_VIA(b)
            v.SetPosition(q); v.SetWidth(VIA_D); v.SetDrill(VIA_DRILL); v.SetNet(gnd)
            v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); b.Add(v)
            holes.append((q, VIA_DRILL // 2))

        placed = 0
        if rnd == 0 and grid:
            # stitching vias on a grid wherever both layers are poured: joins the pieces of the two pours
            g = F(grid)
            y = bb.GetY() + g // 2
            while y < bb.GetBottom():
                x = bb.GetX() + g // 2
                while x < bb.GetRight():
                    q = pcbnew.VECTOR2I(int(x), int(y))
                    if spot_ok(None, None, q):
                        add_via(q); placed += 1
                    x += g
                y += g
            print(f"grid: {placed} stitching vias every {grid} mm", flush=True)
        if rnd == 0 and ep:
            # thermal vias inside the exposed pads of the net (2 mm^2 or more, SMD): 0.3 mm holes on a 1.1 mm grid,
            # each fully inside the pad; parts in --skip are left alone (the user's)
            nep = 0
            for fp in b.GetFootprints():
                if fp.GetReference() in skip:
                    continue
                for p in fp.Pads():
                    if p.GetNetCode() != gnd.GetNetCode() or p.GetDrillSize().x > 0:
                        continue
                    bx = p.GetBoundingBox()
                    if bx.GetWidth() * bx.GetHeight() < F(2) * F(2) / 2:
                        continue
                    r = VIA_D // 2
                    pitch = F(1.1)
                    nx = max(1, int((bx.GetWidth() - 2 * r) // pitch) + 1)
                    ny = max(1, int((bx.GetHeight() - 2 * r) // pitch) + 1)
                    c0 = bx.Centre()
                    for i in range(nx):
                        for j in range(ny):
                            q = pcbnew.VECTOR2I(int(c0.x + (i - (nx - 1) / 2) * pitch), int(c0.y + (j - (ny - 1) / 2) * pitch))
                            ring = [pcbnew.VECTOR2I(int(q.x + r * math.cos(k * math.pi / 4)), int(q.y + r * math.sin(k * math.pi / 4)))
                                    for k in range(8)]
                            if not all(p.HitTest(pt) for pt in ring):
                                continue
                            if any(z.Outline().Contains(pt) for z in keepouts for pt in ring):
                                continue
                            if any(math.hypot(h.x - q.x, h.y - q.y) < hr + VIA_DRILL // 2 + hole_gap for h, hr in holes):
                                continue
                            if not all(clear(L, pcbnew.SHAPE_CIRCLE(q, r), q.x - r, q.y - r, q.x + r, q.y + r) for L in obst):
                                continue
                            add_via(q); nep += 1; placed += 1
            print(f"exposed pads: {nep} thermal vias", flush=True)
        if rnd == 0 and grid:
            for z in zones:
                z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
            pcbnew.ZONE_FILLER(b).Fill(b.Zones())
        # every piece of either pour not joined to the main body gets a via where it overlaps a piece of the
        # other layer's pour that is
        allp, main_set = ground_groups(b, gnd, zones)
        pieces = 0
        for i, (L, ol) in enumerate(allp):
            if i in main_set or abs(ol.Area()) < F(0.5) * F(0.5):
                continue
            targets = [allp[j][1] for j in main_set if allp[j][0] != L]
            bx = ol.BBox()
            step = max(F(0.3), int(math.sqrt(bx.GetWidth() * bx.GetHeight() / 800.0)))
            found = None
            y = bx.GetY() + step // 2
            while y < bx.GetBottom() and not found:
                x = bx.GetX() + step // 2
                while x < bx.GetRight():
                    q = pcbnew.VECTOR2I(int(x), int(y))
                    if ol.PointInside(q) and any(t.PointInside(q) for t in targets) and spot_ok(None, None, q):
                        found = q
                        break
                    x += step
                y += step
            if found:
                add_via(found); placed += 1; pieces += 1
        print(f"pieces: {len(allp) - len(main_set)} not joined; {pieces} vias added to join them", flush=True)
        for fp in b.GetFootprints():
            for p in fp.Pads():
                if p.m_Uuid.AsString() not in want or p.GetDrillSize().x > 0:
                    continue
                L = pcbnew.F_Cu if p.IsOnLayer(pcbnew.F_Cu) else pcbnew.B_Cu
                c = p.GetPosition()
                half = max(p.GetBoundingBox().GetWidth(), p.GetBoundingBox().GetHeight()) / 2
                done = False
                # first a plain track out to this layer's pour, where it comes near (fine-pitch pins: the pour
                # keeps its clearance from the neighbours and never reaches the pin itself)
                fills = [z.GetFilledPolysList(L) for z in zones if z.IsOnLayer(L)]
                inside = lambda pt: any(f.Contains(pt) for f in fills)
                for d in (0.3, 0.45, 0.6, 0.8, 1.0, 1.3):
                    for k in range(16):
                        a = k * math.pi / 8
                        dist = half + F(d)
                        q = pcbnew.VECTOR2I(int(c.x + dist * math.cos(a)), int(c.y + dist * math.sin(a)))
                        m = LINK_W
                        if not all(inside(pcbnew.VECTOR2I(q.x + dx, q.y + dy)) for dx, dy in ((0, 0), (m, 0), (-m, 0), (0, m), (0, -m))):
                            continue
                        seg = pcbnew.SHAPE_SEGMENT(c, q, LINK_W)
                        if clear(L, seg, min(c.x, q.x) - m, min(c.y, q.y) - m, max(c.x, q.x) + m, max(c.y, q.y) + m):
                            t = pcbnew.PCB_TRACK(b)
                            t.SetStart(c); t.SetEnd(q); t.SetWidth(LINK_W); t.SetLayer(L); t.SetNet(gnd); b.Add(t)
                            placed += 1; done = True
                            break
                    if done:
                        break
                for d in (0.55, 0.7, 0.9, 1.1, 1.4, 1.8):
                    if done:
                        break
                    for k in range(16):
                        a = k * math.pi / 8
                        dist = half + F(d)
                        q = pcbnew.VECTOR2I(int(c.x + dist * math.cos(a)), int(c.y + dist * math.sin(a)))
                        if spot_ok(p, L, q):
                            add_via(q)
                            t = pcbnew.PCB_TRACK(b)
                            t.SetStart(c); t.SetEnd(q); t.SetWidth(LINK_W); t.SetLayer(L); t.SetNet(gnd); b.Add(t)
                            placed += 1; done = True
                            break
                    if done:
                        break
        for z in zones:
            z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
        pcbnew.ZONE_FILLER(b).Fill(b.Zones())
        b.Save(pcb)
        total += placed
        print(f"round {rnd + 1}: {len(want)} open {net} pads, {placed} stitched", flush=True)
        if not placed:
            break
    # vias the last fill left touching nothing (no pour on either layer, no track)
    b = pcbnew.LoadBoard(pcb)
    gnd = b.FindNet(net)
    zones = [z for z in b.Zones() if not z.GetIsRuleArea() and z.GetNetname() == net]
    ends = {(t.GetStart().x, t.GetStart().y) for t in b.GetTracks() if t.Type() == pcbnew.PCB_TRACE_T} | \
           {(t.GetEnd().x, t.GetEnd().y) for t in b.GetTracks() if t.Type() == pcbnew.PCB_TRACE_T}
    gone = 0
    for v in list(b.GetTracks()):
        if v.Type() != pcbnew.PCB_VIA_T or v.GetNetCode() != gnd.GetNetCode():
            continue
        q = v.GetPosition()
        hits = sum(1 for z in zones for L in (pcbnew.F_Cu, pcbnew.B_Cu)
                   if z.IsOnLayer(L) and z.GetFilledPolysList(L).Contains(q))
        if (q.x, q.y) not in ends and hits < 2:
            b.Delete(v); gone += 1
    if gone:
        pcbnew.ZONE_FILLER(b).Fill(b.Zones())
        b.Save(pcb)
        print(f"removed {gone} vias joining nothing")
    left = open_pads(pcb, net)
    print(f"{total} vias added; {len(left)} {net} pads still open")


if __name__ == "__main__":
    main()
