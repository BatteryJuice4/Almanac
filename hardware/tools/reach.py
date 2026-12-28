#!/usr/bin/env python3
"""reach.py: route a few leftover connections Freerouting gave up on, one pad at a time.

  python3 hardware/tools/reach.py board.kicad_pcb REF:PAD [REF:PAD ...] [--width MM] [--grid MM] [--margin MM]

For each pad: a grid search (A*) from the pad to the nearest copper of its own net not already joined to it, on every signal layer (layers of
type power, such as Rev 0's ground plane In1.Cu, are crossed by vias only), with a via where it changes layer. Each
grid point is checked with KiCad's own shapes against other nets' pads, tracks and vias plus the clearance, the
board edge and the keep-outs; zones are ignored (they're refilled after). The path is written as straight tracks and
vias of the net's class via size; no via touches an SMD pad (0.1 mm). Run DRC after.
"""
import heapq
import json
import math
import os
import sys

import pcbnew

MM = pcbnew.FromMM


def main():
    a = sys.argv[1:]
    pcb = a[0]

    def opt(name, d):
        return float(a[a.index(name) + 1]) if name in a else d
    width, grid, margin = MM(opt("--width", 0.2)), MM(opt("--grid", 0.05)), MM(opt("--margin", 3))
    targets = [x for x in a[1:] if ":" in x]
    b = pcbnew.LoadBoard(pcb)
    pro = json.load(open(os.path.splitext(pcb)[0] + ".kicad_pro"))
    clr = MM(max(c["clearance"] for c in pro["net_settings"]["classes"]))
    via_d, via_drill = MM(0.6), MM(0.3)
    edge_clr = b.GetDesignSettings().m_CopperEdgeClearance
    hole_gap = MM(0.25)
    layers = [l for l in b.GetEnabledLayers().CuStack() if b.GetLayerType(l) != pcbnew.LT_POWER]
    allcu = list(b.GetEnabledLayers().CuStack())
    edges = [d for d in b.GetDrawings() if d.GetLayer() == pcbnew.Edge_Cuts]
    keepouts = [z for z in b.Zones() if z.GetIsRuleArea() and (z.GetDoNotAllowTracks() or z.GetDoNotAllowVias())]
    for fp in b.GetFootprints():
        keepouts += [z for z in fp.Zones() if z.GetIsRuleArea() and (z.GetDoNotAllowTracks() or z.GetDoNotAllowVias())]
    done = 0
    for tgt in targets:
        ref, num = tgt.split(":")
        pad = b.FindFootprintByReference(ref).FindPadByNumber(num)
        net = pad.GetNetCode()
        items = [t for t in b.GetTracks()] + [p for fp in b.GetFootprints() for p in fp.Pads()]
        # the goal is copper of the net not yet joined to this pad (its own island is passable but no goal);
        # Python wrappers are new objects each time: compare ids, not "is"
        b.BuildConnectivity()
        island = {pad.m_Uuid.AsString()} | {i.m_Uuid.AsString() for i in b.GetConnectivity().GetConnectedItems(pad)}
        own = [i for i in items if i.GetNetCode() == net and i.m_Uuid.AsString() not in island]
        if not own:
            print(f"{tgt}: already joined to the rest of its net")
            continue
        other = [i for i in items if i.GetNetCode() != net]
        holes = [(i.GetPosition(), i.GetDrillValue() / 2 if i.Type() == pcbnew.PCB_VIA_T else
                  max(i.GetDrillSize().x, i.GetDrillSize().y) / 2) for i in items
                 if i.m_Uuid.AsString() not in island and (i.Type() == pcbnew.PCB_VIA_T or (isinstance(i, pcbnew.PAD) and i.GetDrillSize().x > 0))]
        s = pad.GetPosition()
        # the goal: nearest same-net copper; the search window covers both ends
        gx = min(own, key=lambda i: (i.GetPosition() - s).EuclideanNorm()).GetPosition()
        x0, y0 = min(s.x, gx.x) - margin, min(s.y, gx.y) - margin
        x1, y1 = max(s.x, gx.x) + margin, max(s.y, gx.y) + margin
        win = pcbnew.BOX2I(pcbnew.VECTOR2I(int(x0), int(y0)), pcbnew.VECTOR2I(int(x1 - x0), int(y1 - y0)))
        near_other = {l: [(i, i.GetEffectiveShape(l)) for i in other if i.IsOnLayer(l)
                          and i.GetBoundingBox().Intersects(win)] for l in allcu}
        near_own = {l: [i.GetEffectiveShape(l) for i in own if i.IsOnLayer(l) and i.GetBoundingBox().Intersects(win)]
                    for l in layers}
        cache = {}

        def pt(ix, iy):
            return pcbnew.VECTOR2I(int(x0 + ix * grid), int(y0 + iy * grid))

        def free(ix, iy, l, r):
            k = (ix, iy, l, r)
            if k in cache:
                return cache[k]
            p = pt(ix, iy)
            c = pcbnew.SHAPE_CIRCLE(p, int(r))
            ok = all(not sh.Collide(c, int(clr)) for _, sh in near_other[l])
            if ok:
                ok = all(not e.GetEffectiveShape().Collide(c, int(edge_clr)) for e in edges)
            if ok:
                ok = not any(z.IsOnLayer(l) and z.Outline().Collide(p, int(r)) for z in keepouts)
            cache[k] = ok
            return ok

        # no via in or touching an SMD pad, its own net's included (solder would wick into it)
        smd = [p.GetEffectiveShape(l) for p in items if isinstance(p, pcbnew.PAD) and
               p.GetAttribute() == pcbnew.PAD_ATTRIB_SMD and p.GetBoundingBox().Intersects(win)
               for l in (pcbnew.F_Cu, pcbnew.B_Cu) if p.IsOnLayer(l)]

        def via_ok(ix, iy):
            if not all(free(ix, iy, l, via_d / 2) for l in allcu):
                return False
            p = pt(ix, iy)
            if any(sh.Collide(pcbnew.SHAPE_CIRCLE(p, int(via_d / 2)), int(MM(0.1))) for sh in smd):
                return False
            return all((p - h).EuclideanNorm() >= via_drill / 2 + hr + hole_gap for h, hr in holes)

        def goal(ix, iy, l):
            c = pcbnew.SHAPE_CIRCLE(pt(ix, iy), int(width / 2))
            return any(sh.Collide(c, 0) for sh in near_own[l])

        nx, ny = int((x1 - x0) / grid), int((y1 - y0) / grid)
        six, siy = round((s.x - x0) / grid), round((s.y - y0) / grid)
        start_layers = [l for l in layers if pad.IsOnLayer(l)]
        h = lambda ix, iy: math.hypot(ix - (gx.x - x0) / grid, iy - (gx.y - y0) / grid)
        openq = [(h(six, siy), 0.0, six, siy, l, None) for l in start_layers]
        came, best = {}, {}
        end = None
        pad_shape = {l: pad.GetEffectiveShape(l) for l in start_layers}
        while openq:
            f, g, ix, iy, l, prev = heapq.heappop(openq)
            k = (ix, iy, l)
            if k in came:
                continue
            came[k] = prev
            if g > 0 and goal(ix, iy, l):
                end = k
                break
            steps = [(ix + dx, iy + dy, l, math.hypot(dx, dy)) for dx in (-1, 0, 1) for dy in (-1, 0, 1) if dx or dy]
            if via_ok(ix, iy):
                steps += [(ix, iy, m, 12.0) for m in layers if m != l]
            for jx, jy, m, cost in steps:
                if not (0 <= jx <= nx and 0 <= jy <= ny) or (jx, jy, m) in came:
                    continue
                # inside its own pad any point is fine; elsewhere it must clear other copper
                inpad = m in pad_shape and pad_shape[m].Collide(pt(jx, jy), 0)
                if m == l and not inpad and not free(jx, jy, m, width / 2):
                    continue
                ng = g + cost
                if ng < best.get((jx, jy, m), 1e18):
                    best[(jx, jy, m)] = ng
                    heapq.heappush(openq, (ng + h(jx, jy), ng, jx, jy, m, k))
        if not end:
            print(f"{tgt}: no path found ({len(came)} points searched)")
            continue
        path = []
        k = end
        while k:
            path.append(k)
            k = came[k]
        path.reverse()
        # straight runs between turns and layer changes
        nets = b.FindNet(pad.GetNetname())
        added = 0
        run = [path[0]]
        for i in range(1, len(path)):
            a0, a1 = path[i - 1], path[i]
            if a1[2] != a0[2]:
                _seg(b, run, pt, nets, width); added += 1
                v = pcbnew.PCB_VIA(b); v.SetPosition(pt(a1[0], a1[1])); v.SetDrill(int(via_drill))
                v.SetWidth(pcbnew.F_Cu, int(via_d)); v.SetLayerPair(pcbnew.F_Cu, pcbnew.B_Cu); v.SetNet(nets)
                b.Add(v)
                run = [a1]
                continue
            if len(run) >= 2:
                d0 = (run[-1][0] - run[-2][0], run[-1][1] - run[-2][1])
                d1 = (a1[0] - a0[0], a1[1] - a0[1])
                if d0 != d1:
                    _seg(b, run, pt, nets, width); added += 1
                    run = [a0]
            run.append(a1)
        _seg(b, run, pt, nets, width)
        print(f"{tgt}: routed, {len(path)} grid steps, {sum(1 for i in range(1, len(path)) if path[i][2] != path[i-1][2])} vias")
        done += 1
    if done:
        b.Save(pcb)


def _seg(b, run, pt, net, width):
    if len(run) < 2:
        return
    t = pcbnew.PCB_TRACK(b)
    t.SetStart(pt(run[0][0], run[0][1])); t.SetEnd(pt(run[-1][0], run[-1][1]))
    t.SetLayer(run[0][2]); t.SetWidth(int(width)); t.SetNet(net)
    b.Add(t)


if __name__ == "__main__":
    main()
