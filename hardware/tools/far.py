#!/usr/bin/env python3
"""far.py: list the capacitors and inductors farther than LIMIT mm from the chip pin they serve.

  python3 hardware/tools/far.py board.kicad_pcb [LIMIT]

A part serves a chip pin when it shares a net (not GND) with a pad of a U* footprint on the same side; its distance
is from its pad to the nearest such chip pad. The last line is the list in near.py's PART=REF.PAD form, nearest
first, to move them.
"""
import sys

import pcbnew

b=pcbnew.LoadBoard(sys.argv[1]); lim=float(sys.argv[2]) if len(sys.argv)>2 else 3.0
ics=[f for f in b.GetFootprints() if f.GetReference().startswith("U")]
out=[]
for f in b.GetFootprints():
    r=f.GetReference()
    if not (r.startswith("C") or r.startswith("L")) or f.GetPadCount()!=2: continue
    best=None
    for p in f.Pads():
        n=p.GetNetname()
        if n in ("GND","") : continue
        for u in ics:
            if u.IsFlipped()!=f.IsFlipped(): continue
            for q in u.Pads():
                if q.GetNetname()==n:
                    d=pcbnew.ToMM((p.GetPosition()-q.GetPosition()).EuclideanNorm())
                    if best is None or d<best[0]: best=(d,u.GetReference(),q.GetNumber(),n)
    if best and best[0]>lim: out.append((best[0],r,best[1],best[2],best[3]))
for o in sorted(out,reverse=True): print("%5.1f %s -> %s.%s (%s)"%o)
print(len(out),"parts farther than",lim,"mm from their chip pin")
print(" ".join(f"{o[1]}={o[2]}.{o[3]}" for o in sorted(out)))
