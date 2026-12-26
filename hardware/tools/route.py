#!/usr/bin/env python3
"""route.py: route a board's non-critical nets with Freerouting (CLAUDE.md §10: Claude routes the non-critical
nets; the user routes the critical sections).

  python3 hardware/tools/route.py hardware/slot/slot.kicad_pcb [--exclude NET ...] [--exclude-parts REF ...]
      [--exclude-pads REF:NUM ...] [--passes N] [--keep-tracks] [--ses ROUTED.ses] [--optimize]

What it does: copies the board, takes the excluded nets off their pads in the copy (so Freerouting sees those pads
as obstacles and leaves them for the user; --exclude-parts does the same for every pad of those parts, --exclude-pads
for single pads), exports a Specctra DSN, runs Freerouting headless, and imports the
session into the real board, then saves it. On a board with an inner plane (a zone on a layer of type power, e.g.
Rev 0's GND on In1.Cu), Freerouting joins that net's pads to the plane with vias, so don't exclude it. Existing tracks are removed first unless --keep-tracks.
Freerouting: ~/.local/opt/freerouting-2.6.0.jar on the portable Java 25 in ~/.local/opt/jre25 (installed
2026-12-25; the laptop has 3.7 GB of RAM, so Java gets at most 1 GB).
"""
import os
import shutil
import subprocess
import sys
import tempfile

import pcbnew

JAVA = os.path.expanduser("~/.local/opt/jre25/bin/java")
JAR = os.path.expanduser("~/.local/opt/freerouting-2.6.0.jar")


def main():
    args = sys.argv[1:]
    pcb = os.path.abspath(args[0])
    if "--ses" in args:  # import a session already routed (and finish), without routing again
        return finish(pcb, args[args.index("--ses") + 1], args)
    exclude, parts, pads = set(), set(), set()
    passes = 30
    i = 1
    while i < len(args):
        if args[i] == "--exclude":
            i += 1
            while i < len(args) and not args[i].startswith("--"):
                exclude.add(args[i]); i += 1
            continue
        if args[i] == "--exclude-parts":
            i += 1
            while i < len(args) and not args[i].startswith("--"):
                parts.add(args[i]); i += 1
            continue
        if args[i] == "--exclude-pads":  # REF:NUMBER, e.g. U2:11 (a thermal pad the user routes)
            i += 1
            while i < len(args) and not args[i].startswith("--"):
                pads.add(args[i]); i += 1
            continue
        if args[i] == "--passes":
            passes = int(args[i + 1]); i += 2; continue
        i += 1
    work = tempfile.mkdtemp(prefix="route-")
    base = os.path.splitext(os.path.basename(pcb))[0]
    # the copy keeps the project file beside it so the net classes come along
    for ext in (".kicad_pcb", ".kicad_pro"):
        src = os.path.splitext(pcb)[0] + ext
        if os.path.exists(src):
            shutil.copy(src, os.path.join(work, base + ext))
    copy = pcbnew.LoadBoard(os.path.join(work, base + ".kicad_pcb"))
    if "--keep-tracks" not in args:
        for t in list(copy.GetTracks()):
            copy.Delete(t)
    off = 0
    for fp in copy.GetFootprints():
        for p in fp.Pads():
            if p.GetNetname().lstrip("/") in exclude or p.GetNetname() in exclude or fp.GetReference() in parts \
                    or f"{fp.GetReference()}:{p.GetNumber()}" in pads:
                p.SetNetCode(0); off += 1
    # Freerouting doesn't know KiCad's copper-to-edge clearance: a keep-out band that wide inside the board's edge
    # (in the copy only), cut around any pad it touches (castellations), so those pads stay reachable.
    edge = copy.GetDesignSettings().m_CopperEdgeClearance
    bb = copy.GetBoardEdgesBoundingBox()
    x0, y0, x1, y1 = bb.GetX(), bb.GetY(), bb.GetRight(), bb.GetBottom()
    pboxes = [p.GetBoundingBox() for fp in copy.GetFootprints() for p in fp.Pads()]
    pieces = []
    for rx0, ry0, rx1, ry1 in ((x0, y0, x1, y0 + edge), (x0, y1 - edge, x1, y1),
                               (x0, y0, x0 + edge, y1), (x1 - edge, y0, x1, y1)):
        horiz = (rx1 - rx0) > (ry1 - ry0)
        lo, hi = (rx0, rx1) if horiz else (ry0, ry1)
        cuts = sorted((pb.GetX(), pb.GetRight()) if horiz else (pb.GetY(), pb.GetBottom()) for pb in pboxes
                      if pb.GetX() < rx1 and pb.GetRight() > rx0 and pb.GetY() < ry1 and pb.GetBottom() > ry0)
        cur = lo
        for a, b in cuts + [(hi, hi)]:
            if a > cur:
                pieces.append((cur, ry0, a, ry1) if horiz else (rx0, cur, rx1, a))
            cur = max(cur, b)
    for rx0, ry0, rx1, ry1 in pieces:
        for layer in copy.GetEnabledLayers().CuStack():
            z = pcbnew.ZONE(copy)
            z.SetIsRuleArea(True); z.SetDoNotAllowTracks(True); z.SetDoNotAllowVias(True)
            z.SetDoNotAllowPads(False); z.SetDoNotAllowFootprints(False); z.SetDoNotAllowZoneFills(False)
            z.SetLayer(layer)
            ol = z.Outline(); ol.NewOutline()
            for x, y in ((rx0, ry0), (rx1, ry0), (rx1, ry1), (rx0, ry1)):
                ol.Append(int(x), int(y))
            copy.Add(z)
    dsn = os.path.join(work, base + ".dsn")
    ses = os.path.join(work, base + ".ses")
    if not pcbnew.ExportSpecctraDSN(copy, dsn):
        sys.exit("DSN export failed")
    print(f"excluded {len(exclude)} nets and {len(parts)} parts ({off} pads); routing in {work}", flush=True)
    r = subprocess.run([JAVA, "-Xmx1000m", "-jar", JAR, "-de", dsn, "-do", ses, "-mp", str(passes), "-mt", "1",
                        # The optimizer only tidies, and on the main board it ran over an hour without finishing:
                        # it is off unless --optimize is given.
                        "--router.optimizer.enabled=" + ("true" if "--optimize" in args else "false"),
                        "--gui.enabled=false", "--api_server.enabled=false"], cwd=work)
    if r.returncode != 0 or not os.path.exists(ses):
        sys.exit(f"Freerouting failed ({r.returncode}); files in {work}")
    finish(pcb, ses, args)


def finish(pcb, ses, args):
    import json
    board = pcbnew.LoadBoard(pcb)
    if "--keep-tracks" not in args:
        for t in list(board.GetTracks()):
            board.Delete(t)
    if not pcbnew.ImportSpecctraSES(board, ses):
        sys.exit("SES import failed")
    # Freerouting sometimes necks a track down below its class's width in a tight spot: put it back (DRC then
    # shows whether it fits there).
    # (The net class object doesn't come through KiCad's Python binding: the widths are read from the project.)
    pro = os.path.splitext(pcb)[0] + ".kicad_pro"
    widths = {c["name"]: pcbnew.FromMM(c["track_width"]) for c in json.load(open(pro))["net_settings"]["classes"]}
    widened = 0
    for t in board.GetTracks():
        if t.Type() == pcbnew.PCB_TRACE_T and t.GetNet():
            w = widths.get(t.GetNet().GetNetClassName().split(",")[0], widths.get("Default", 0))
            if w and t.GetWidth() < w:
                t.SetWidth(w); widened += 1
    board.Save(pcb)
    n = sum(1 for _ in board.GetTracks())
    print(f"imported {n} tracks and vias into {pcb}; widened {widened} narrow tracks")


if __name__ == "__main__":
    main()
