#!/usr/bin/env python3
"""widen.py: put necked-down tracks back toward their net class width where there is room.

  python3 hardware/tools/widen.py board.kicad_pcb [--nets NET ...] [--steps 0.4,0.35,0.3,0.25,0.2]

The autorouter narrows a track to fit between fine-pitch pins and may keep it narrow far from them. For each
unlocked track of the given nets (default: every net whose class is wider than its narrowest track), tries the
widths in --steps from the class width down, keeping the widest whose shape clears every other net's track, via
and pad on its layer by the class clearance (KiCad's own shapes). Zones are ignored: refill and run DRC after.
"""
import json
import os
import sys

import pcbnew

F = pcbnew.FromMM


def main():
    a = sys.argv[1:]
    pcb = a[0]
    pro = json.load(open(os.path.splitext(pcb)[0] + ".kicad_pro"))
    ns = pro["net_settings"]
    cls = {c["name"]: c for c in ns["classes"]}
    pattern = {p["pattern"]: p["netclass"] for p in ns.get("netclass_patterns", [])}
    steps = [float(x) for x in (a[a.index("--steps") + 1] if "--steps" in a else "0.4,0.35,0.3,0.25,0.2").split(",")]
    only = set(a[a.index("--nets") + 1:]) if "--nets" in a else None
    clr = F(max(c["clearance"] for c in ns["classes"]))
    b = pcbnew.LoadBoard(pcb)
    tracks = [t for t in b.GetTracks()]
    pads = [p for fp in b.GetFootprints() for p in fp.Pads()]
    changed = 0
    for t in tracks:
        if t.Type() == pcbnew.PCB_VIA_T or t.IsLocked():
            continue
        net = t.GetNetname()
        if only is not None and net not in only:
            continue
        want = F(cls[pattern.get(net, "Default")]["track_width"])
        if t.GetWidth() >= want:
            continue
        layer = t.GetLayer()
        box = t.GetBoundingBox()
        box.Inflate(F(1))
        near = [i for i in tracks + pads if i.GetNetCode() != t.GetNetCode() and i.IsOnLayer(layer)
                and box.Intersects(i.GetBoundingBox())]
        old = t.GetWidth()
        for w in steps:
            w = F(w)
            if w > want or w <= old:
                continue
            t.SetWidth(w)
            s = t.GetEffectiveShape(layer)
            if not any(s.Collide(i.GetEffectiveShape(layer), clr - 1) for i in near):
                changed += 1
                break
            t.SetWidth(old)
    b.Save(pcb)
    print(f"{changed} tracks widened", flush=True)
    os._exit(0)  # pcbnew's SWIG objects crash on exit after edits


if __name__ == "__main__":
    main()
