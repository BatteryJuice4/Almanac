#!/usr/bin/env python3
"""The Rev 1 test case: front shell, back shell, battery door and button pack (build123d; 2026-12-28).

Run with the CAD environment: `~/.venvs/cad/bin/python hardware/case/case.py` (build123d 0.15; `uv venv` +
`uv pip install build123d`). Built around `hardware/rev1/mech.py`, which holds every place the case touches.
Writes STEP (to edit) and STL (to print) to `hardware/case/rev1/`, and checks the case against stand-ins for the
board, panel, battery, speakers, USB-C, jack and a flush cartridge (`--check`).

Rules (hardware/case/README.md): prints without supports (flat faces on the bed, 45° chamfers, short bridges,
teardrop holes in walls), PETG/ASA, heat-set M2 inserts, fit clearances in FIT below.

Coordinates: X = the case's x seen from the front (left 0, right 86), Y up (bottom 0, top 136), Z from the back
face (0) to the front face (18). Board (x, y) from mech.py -> (x + 3, 133 - y).
"""
import pathlib
import sys

from build123d import (Align, Axis, Box, Cylinder, Cone, Pos, Rot, RectangleRounded, Rectangle, Unit,
                       export_step, export_stl, export_gltf, extrude, chamfer, Compound, Polygon)

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "rev1"))
import mech as M  # noqa: E402

FIT = dict(slide=0.2, key=0.25, panel=0.3, insert_d=3.2, insert_l=4.0, screw_d=2.4, head_d=4.2, head_h=1.6,
           boss_d=5.6, tongue=0.9, tongue_h=1.0, tongue_gap=0.15)
W, H, D = M.CASE["w"], M.CASE["h"], M.CASE["d"]
WALL, BACK, FRONT, R = M.CASE["wall"], M.CASE["back"], M.CASE["front"], M.CASE["corner"]
ZB, ZF = M.Z_BOARD_BACK, M.Z_BOARD_FRONT
OUT = pathlib.Path(__file__).resolve().parent / "rev1"


def X(bx):
    return bx + M.CASE["margin"]


def Y(by):
    return H - M.CASE["margin"] - by


def slab(w, h, r, z0, z1, cx=W / 2, cy=H / 2):
    """A rounded rectangle from z0 to z1, centred on (cx, cy)."""
    return Pos(cx, cy, z0) * extrude(RectangleRounded(w, h, r) if r > 0 else Rectangle(w, h), z1 - z0)


def box(x0, y0, x1, y1, z0, z1):
    return Pos(min(x0, x1), min(y0, y1), z0) * Box(abs(x1 - x0), abs(y1 - y0), z1 - z0,
                                                   align=(Align.MIN, Align.MIN, Align.MIN))


def bbox_board(x0, y0, x1, y1, z0, z1):
    """A box given in board coordinates (y down)."""
    return box(X(x0), Y(y0), X(x1), Y(y1), z0, z1)


def cyl_z(cx, cy, d, z0, z1):
    return Pos(cx, cy, z0) * Cylinder(d / 2, z1 - z0, align=(Align.CENTER, Align.CENTER, Align.MIN))


def teardrop_y(cx, cz, d, y0, y1):
    """A hole along Y through a vertical wall with a 45° roof, so it prints without support."""
    c = Pos(cx, y0, cz) * Rot(-90, 0, 0) * Cylinder(d / 2, y1 - y0, align=(Align.CENTER, Align.CENTER, Align.MIN))
    s = d / 2 * 0.7071
    roof = Pos(cx, y0, cz) * Rot(0, 45, 0) * Box(d / 2 * 1.0, y1 - y0, d / 2 * 1.0,
                                                 align=(Align.CENTER, Align.MIN, Align.CENTER))
    roof = Pos(0, 0, s * 0.0) * roof
    return c + roof


def slot_x(cy, cz, len_y, h_z, x0, x1, r=0.0):
    """A rectangular opening through a side wall (along X)."""
    return box(x0, cy - len_y / 2, x1, cy + len_y / 2, cz - h_z / 2, cz + h_z / 2)


# ------------------------------------------------------------------------------------------------ the shells
def front_shell():
    z0, z1 = ZF, D
    body = slab(W, H, R, z0, z1)
    body = chamfer(body.edges().group_by(Axis.Z)[-1], 0.8)                  # front edge (45°, prints face down)
    body -= slab(W - 2 * WALL, H - 2 * WALL, R - WALL, z0, z1 - FRONT)
    # the screen window: the viewing area plus 0.5, its edge bevelled 45° toward the front
    v = M.VIEW
    ww, wh = v["w"] + 1.0, v["h"] + 1.0
    cx, cy = X(v["cx"]), Y(v["cy"])
    body -= slab(ww, wh, 0.8, z1 - FRONT - 0.1, z1 + 0.1, cx, cy)
    body -= Pos(cx, cy, z1 - 0.6) * extrude(RectangleRounded(ww, wh, 0.8), 0.7, taper=-45)
    # panel frame: ribs round the glass + touch layer, from the front wall down to the glass's middle
    p = M.PANEL
    gx0, gy0, gx1, gy1 = X(p["x0"]) - FIT["panel"], Y(p["y1"]) - FIT["panel"], X(p["x1"]) + FIT["panel"], \
        Y(p["y0"]) + FIT["panel"]
    zf = z1 - FRONT
    zglass_mid = ZF + p["gap"] + p["t"] / 2
    frame = box(gx0 - 1.0, gy0 - 1.0, gx1 + 1.0, gy1 + 1.0, zglass_mid, zf) - box(gx0, gy0, gx1, gy1, zglass_mid, zf)
    frame -= box(gx1 - 0.1, Y(63.0), gx1 + 1.1, Y(50.0), zglass_mid, zf)    # the panel's FPC leaves on the right
    frame -= box(X(30.0), gy0 - 1.1, X(50.0), gy0 + 0.1, zglass_mid, zf)    # the touch tail folds round the bottom
    body += frame
    # keys: app keys and the d-pad, with a 45° seat on the inside for the key's cone flange
    for kx, ky, _ in M.APP_KEYS:
        body -= cyl_z(X(kx), Y(ky), M.APP_KEY_D + 2 * FIT["key"], zf - 0.1, z1 + 0.1)
        body -= Pos(X(kx), Y(ky), zf - 0.01) * Cone(M.APP_KEY_D / 2 + FIT["key"] + 0.6, M.APP_KEY_D / 2 + FIT["key"],
                                                   0.6, align=(Align.CENTER, Align.CENTER, Align.MIN))
    d = M.DPAD
    body -= cyl_z(X(d["cx"]), Y(d["cy"]), d["d"] + 2 * FIT["key"], zf - 0.1, z1 + 0.1)
    body -= Pos(X(d["cx"]), Y(d["cy"]), zf - 0.01) * Cone(d["d"] / 2 + FIT["key"] + 0.6, d["d"] / 2 + FIT["key"], 0.6,
                                                          align=(Align.CENTER, Align.CENTER, Align.MIN))
    # bosses with heat-set inserts, standing on the board's front face
    for hx, hy in M.HOLES:
        body += cyl_z(X(hx), Y(hy), FIT["boss_d"], ZF, zf)
        body -= cyl_z(X(hx), Y(hy), FIT["insert_d"], ZF - 0.1, ZF + FIT["insert_l"])
    # top edge: the card slot and the infrared window, open toward the seam (no bridges)
    body -= box(X(M.SD["cx"]) - M.SD["w"] / 2, H - WALL - 0.5, X(M.SD["cx"]) + M.SD["w"] / 2, H + 0.1, z0 - 0.1,
                M.SD["z1"])
    ir = M.IR_WINDOW
    body -= box(X(ir["cx"]) - ir["w"] / 2, H - WALL - 0.5, X(ir["cx"]) + ir["w"] / 2, H + 0.1, z0 - 0.1, ir["z1"])
    return body


def back_shell():
    z0, z1 = 0.0, ZF
    body = slab(W, H, R, z0, z1)
    body = chamfer(body.edges().group_by(Axis.Z)[0], 0.8)                   # back edge (on the bed: 45°)
    body -= slab(W - 2 * WALL, H - 2 * WALL, R - WALL, BACK, z1 + 0.1)
    # tongue into the front shell (locates the halves; 0.6 mm clear of the board's edge)
    g, t = FIT["tongue_gap"], FIT["tongue"]
    o = WALL + g
    tongue = slab(W - 2 * o, H - 2 * o, max(R - o, 0.5), z1, z1 + FIT["tongue_h"]) - \
        slab(W - 2 * (o + t), H - 2 * (o + t), max(R - o - t, 0.3), z1 - 0.1, z1 + FIT["tongue_h"] + 0.1)
    for cut in ((X(M.SD["cx"]) - M.SD["w"] / 2, X(M.SD["cx"]) + M.SD["w"] / 2),
                (X(M.IR_WINDOW["cx"]) - M.IR_WINDOW["w"] / 2, X(M.IR_WINDOW["cx"]) + M.IR_WINDOW["w"] / 2)):
        tongue -= box(cut[0], H - 5, cut[1], H + 1, z1 - 0.1, z1 + 2)
    body += tongue

    # ---- the module bay, open to the top edge, its floor the board's back; side walls with the click detent
    b = M.BAY
    bx0, bx1, by_bottom = X(b["x0"]), X(b["x1"]), Y(b["y1"])
    for x0, x1 in ((bx0 - WALL, bx0), (bx1, bx1 + WALL)):
        body += box(x0, by_bottom, x1, H - WALL / 2, 0, ZB - 0.3)
    body -= box(bx0, by_bottom, bx1, H + 0.1, -0.1, ZB)                   # the bay (through the back and the top)
    # the bay's end: a wall each side of the socket at its mouth, so nothing gets into the case beside it
    sk = M.SOCKET
    for x0, x1 in ((bx0 - 0.1, X(40 - sk["w"] / 2 - 0.3)), (X(40 + sk["w"] / 2 + 0.3), bx1 + 0.1)):
        body += box(x0, by_bottom - 1.6, x1, by_bottom, M.LIP["t"], ZB - sk["board"] - 0.2)
    # the lip over the bay's lower 10 mm (on the bed, like the back wall), 1.2 thick
    body += box(bx0, by_bottom, bx1, by_bottom + M.LIP["h"], 0, M.LIP["t"])
    # detent: a springy strip cut in each side wall, a 45°/45° bump 0.8 deep, 2 mm long
    dy = Y(M.DETENT["y"])
    for side, xw in ((-1, bx0), (1, bx1)):
        for yc in (dy - 4.3, dy + 4.3):
            body -= box(xw - WALL * (side < 0) - 0.1 * (side < 0) + (0 if side < 0 else -0.1), yc - 0.3,
                        xw + WALL * (side > 0) + 0.1, yc + 0.3, 2.5, ZB)
        dep = M.DETENT["depth"]
        bump = Pos(xw, dy, 4.5) * Rot(0, 0, 0) * extrude(
            Polygon((0, -1.0 - dep), (0, 1.0 + dep), (-side * dep, 1.0), (-side * dep, -1.0), align=None), 2.0)
        bump = Pos(0, 0, -1.0) * bump
        body += bump

    # ---- screw bosses: from the back wall to the board's back, counterbored for M2 heads from outside
    for hx, hy in M.HOLES:
        body += cyl_z(X(hx), Y(hy), FIT["boss_d"], 0, ZB)
        body -= cyl_z(X(hx), Y(hy), FIT["screw_d"], -0.1, ZB + 0.1)
        body -= cyl_z(X(hx), Y(hy), FIT["head_d"], -0.1, FIT["head_h"])

    # ---- battery: an opening bevelled 45° (wider outside) for the door, and ribs round the cell
    bt = M.BATTERY
    m = 0.4
    ix0, iy0, ix1, iy1 = X(bt["x0"]) - m, Y(bt["y1"]) - m, X(bt["x1"]) + m, Y(bt["y0"]) + m
    body -= Pos((ix0 + ix1) / 2, (iy0 + iy1) / 2, -0.01) * extrude(
        Rectangle(ix1 - ix0 + 2 * BACK, iy1 - iy0 + 2 * BACK), BACK + 0.02, taper=45)
    ribs = box(ix0 - 1.0, iy0 - 1.0, ix1 + 1.0, iy1 + 1.0, BACK, ZB - 0.5) - box(ix0, iy0, ix1, iy1, BACK - 0.1, ZB)
    ribs -= box(ix0 + 4, iy0 - 1.2, ix0 + 14, iy0 + 0.1, BACK, ZB)          # leads: battery plug and the coil
    body += ribs

    # ---- speakers: cradles holding each box against the board's back; grilles in the bottom wall
    for sp in M.SPEAKERS:
        sx0, sx1 = X(sp["cx"]) - sp["w"] / 2 - 0.3, X(sp["cx"]) + sp["w"] / 2 + 0.3
        sy1 = Y(sp["y0"]) + 0.3
        sy0 = Y(sp["y0"] + sp["l"]) - 0.3
        ztop = ZB - 0.2 - sp["t"]
        body += box(sx0, sy0, sx1, sy1, BACK, ztop) - box(sx0 + 1.0, sy0 - 0.1, sx1 - 1.0, sy1 - 1.0, BACK - 0.1, ztop + 0.1)
        body += box(sx0 - 1.0, sy0, sx0, sy1, BACK, ZB - 0.5) + box(sx1, sy0, sx1 + 1.0, sy1, BACK, ZB - 0.5)
        # a duct from the speaker's port (its bottom end) to the grille: walls round it, foam closes the top
        dz0, dz1 = ztop - 0.2, ZB - 0.3
        body += box(sx0 - 0.8, WALL - 0.1, sx0, sy0, dz0, dz1) + box(sx1, WALL - 0.1, sx1 + 0.8, sy0, dz0, dz1)
        body += box(sx0 - 0.8, WALL - 0.1, sx1 + 0.8, sy0, dz0 - 0.8, dz0)
    gz = M.GRILLE["z"]
    for side in (-1, 1):
        for i in range(7):
            for j in (0, 1):
                gx = W / 2 + side * (M.GRILLE["inner"] + i * 1.9 + (0.95 if j else 0.0))
                body -= Pos(gx, -0.1, gz + (0.85 if j else -0.85)) * Rot(-90, 0, 0) * Cylinder(
                    0.55, WALL + 0.2, align=(Align.CENTER, Align.CENTER, Align.MIN))

    # ---- bottom edge: USB-C (opening plus a recess for the plug's overmould) and the headphone jack
    u = M.USB
    ux = X(u["cx"])
    body -= Pos(ux, -0.1, u["z"]) * Rot(-90, 0, 0) * extrude(RectangleRounded(u["w"] + 0.6, u["h"] + 0.5, 1.0),
                                                             WALL + 0.2)
    body -= Pos(ux, -0.1, u["z"]) * Rot(-90, 0, 0) * extrude(RectangleRounded(12.6, 6.8, 3.0), 1.1)
    j = M.JACK
    body -= teardrop_y(X(j["cx"]), j["z"], 6.0, -0.1, WALL + 0.2)

    # ---- right side keys (bridged openings, short) and the left wheel slot
    for ky, klen, _ in M.SIDE_KEYS:
        body -= slot_x(Y(ky), M.SIDE_KEY_Z, klen + 2 * FIT["key"], 3.0 + 2 * FIT["key"], W - WALL - 0.1, W + 0.1)
    wl = M.WHEEL
    body -= slot_x(Y(wl["y"]), wl["z"], 14.0, wl["t"] + 0.6, -0.1, WALL + 0.1)
    return body


def battery_door():
    """Fills the bevelled opening; two tabs at the top go under the shell, a latch at the bottom clicks."""
    bt = M.BATTERY
    m = 0.4 + 0.15                                                          # 0.15 clearance in the opening
    ix0, iy0, ix1, iy1 = X(bt["x0"]) - m, Y(bt["y1"]) - m, X(bt["x1"]) + m, Y(bt["y0"]) + m
    door = Pos((ix0 + ix1) / 2, (iy0 + iy1) / 2, 0) * extrude(
        Rectangle(ix1 - ix0 + 2 * BACK, iy1 - iy0 + 2 * BACK), BACK, taper=45)
    cx = (ix0 + ix1) / 2
    for tx in (cx - 15, cx + 15):                                           # top tabs
        door += box(tx - 4, iy1 - 0.1, tx + 4, iy1 + 1.6, BACK, BACK + 0.6)
    # latch at the bottom: a strip with a hook under the opening's edge, and a finger notch outside
    door += box(cx - 5, iy0 + 0.2, cx + 5, iy0 + 1.2, BACK, BACK + 2.4)
    door += box(cx - 5, iy0 - 0.6, cx + 5, iy0 + 0.2, BACK + 1.6, BACK + 2.4)
    door -= box(cx - 6, iy0 - 1.5, cx + 6, iy0 + 1.0, -0.1, 0.5)
    return door


# ------------------------------------------------------------------------------------------------ the keys
def keys():
    """App keys and the d-pad (printed top face down: the cone flange is a 45° overhang), side keys."""
    parts = []
    zf = D - FRONT
    sw_top = ZF + M.SWITCH_H
    r = M.APP_KEY_D / 2
    for kx, ky, _ in M.APP_KEYS:
        cap = cyl_z(X(kx), Y(ky), M.APP_KEY_D, zf, D + 0.8)
        cap += Pos(X(kx), Y(ky), zf - 0.6) * Cone(r, r + 0.6, 0.6, align=(Align.CENTER, Align.CENTER, Align.MIN))
        cap += cyl_z(X(kx), Y(ky), 3.0, sw_top + 0.1, zf - 0.6)
        parts.append(cap)
    d = M.DPAD
    rd = d["d"] / 2
    cx, cy = X(d["cx"]), Y(d["cy"])
    pad = cyl_z(cx, cy, d["d"], zf, D + 1.0)
    pad += Pos(cx, cy, zf - 0.6) * Cone(rd, rd + 0.6, 0.6, align=(Align.CENTER, Align.CENTER, Align.MIN))
    for sx, sy in d["switches"]:
        pad += cyl_z(X(sx), Y(sy), 2.4, sw_top + 0.1, zf - 0.6)
    pad += cyl_z(cx, cy, 3.0, ZF + 0.4, zf - 0.6)                           # pivot: rocks on the board's centre
    parts.append(pad)
    for ky, klen, _ in M.SIDE_KEYS:                                         # side keys: a flange inside the wall
        k = box(W - WALL - 0.05, Y(ky) - klen / 2, W + 0.6, Y(ky) + klen / 2, M.SIDE_KEY_Z - 1.5, M.SIDE_KEY_Z + 1.5)
        k += box(W - WALL - 0.9, Y(ky) - klen / 2 - 1.0, W - WALL - 0.05, Y(ky) + klen / 2 + 1.0,
                 M.SIDE_KEY_Z - 1.5, M.SIDE_KEY_Z + 1.5)
        parts.append(k)
    return parts


# ------------------------------------------------------------------------------------------------ stand-ins
def stand_ins():
    """Not printed: the parts the case is checked against."""
    s = {}
    s["board"] = slab(M.BOARD["w"], M.BOARD["h"], M.BOARD["corner"], ZB, ZF)
    for hx, hy in M.HOLES:
        s["board"] -= cyl_z(X(hx), Y(hy), 2.2, ZB - 0.1, ZF + 0.1)
    p = M.PANEL
    zp = ZF + p["gap"]
    s["panel+touch"] = bbox_board(p["x0"], p["y0"], p["x1"], p["y1"], zp, zp + p["t"] + M.TOUCH_T)
    bt = M.BATTERY
    s["battery"] = bbox_board(bt["x0"], bt["y0"], bt["x1"], bt["y1"], ZB - bt["t"], ZB)
    c = M.COIL
    s["coil"] = bbox_board(c["x0"], c["y0"], c["x1"], c["y1"], ZB - bt["t"] - c["t"], ZB - bt["t"])
    for i, sp in enumerate(M.SPEAKERS):
        s[f"speaker{i + 1}"] = bbox_board(sp["cx"] - sp["w"] / 2, sp["y0"], sp["cx"] + sp["w"] / 2, sp["y0"] + sp["l"],
                                          ZB - 0.2 - sp["t"], ZB - 0.2)
    u = M.USB
    s["usb-c"] = bbox_board(u["cx"] - u["w"] / 2, M.BOARD["h"] + u["overhang"] - u["l"], u["cx"] + u["w"] / 2,
                            M.BOARD["h"] + u["overhang"],
                            ZB - u["h"], ZB)
    j = M.JACK
    s["jack"] = bbox_board(j["cx"] - j["w"] / 2, M.BOARD["h"] + 1.3 - j["l"], j["cx"] + j["w"] / 2, M.BOARD["h"] + 1.3,
                           ZB - j["h"], ZB)
    s["slot"] = bbox_board(40 - M.SOCKET["w"] / 2, M.SLOT_MOUTH_Y, 40 + M.SOCKET["w"] / 2, M.SLOT_MOUTH_Y + M.SOCKET["l"],
                           ZB - M.SOCKET["board"] - M.SOCKET["h"], ZB)
    # a flush cartridge: 60 x 21 seen from the back, 1.4 thinner under the lip
    b = M.BAY
    cart = bbox_board(b["x0"] + 0.2, -3.0, b["x1"] - 0.2, M.SHELL_END_Y, 0.0, ZB - 0.3 - 0.3)
    cart -= bbox_board(b["x0"], M.SHELL_END_Y - M.LIP["h"], b["x1"], M.SHELL_END_Y + 0.1, -0.1,
                       M.LIP["t"] + M.LIP["clear"])
    for xs in (b["x0"] + 0.2, b["x1"] - 0.2):                               # its detent notches, 2 x 0.8 (45° sides)
        cart -= Pos(X(xs), Y(M.DETENT["y"]), 3.0) * Rot(0, 0, 45) * Box(2.4, 2.4, 6.4, align=(Align.CENTER,) * 3)
    s["cartridge"] = cart
    for i, (kx, ky, _) in enumerate(M.APP_KEYS):
        s[f"switch{i + 1}"] = bbox_board(kx - 2.1, ky - 1.6, kx + 2.1, ky + 1.6, ZF, ZF + M.SWITCH_H)
    return s


def main():
    OUT.mkdir(exist_ok=True)
    fs, bs, door, ks = front_shell(), back_shell(), battery_door(), keys()
    prints = {"front": fs, "back": bs, "door": door, "keys": Compound(children=ks)}
    for name, part in prints.items():
        export_step(part, str(OUT / f"{name}.step"))
        export_stl(part, str(OUT / f"{name}.stl"), tolerance=0.02, angular_tolerance=0.2)
        bb = part.bounding_box()
        print(f"{name:6s} {bb.size.X:6.1f} x {bb.size.Y:6.1f} x {bb.size.Z:5.1f} mm  volume {part.volume / 1000:6.1f} cm3")
    si = stand_ins()
    export_step(Compound(children=[fs, bs, door, *ks, *si.values()]), str(OUT / "assembly.step"))
    if "--glb" in sys.argv:                                                 # for render/ (not kept in the repo)
        g = pathlib.Path(sys.argv[sys.argv.index("--glb") + 1])
        g.mkdir(parents=True, exist_ok=True)
        named = dict(prints)
        named.pop("keys")
        for i, k in enumerate(ks):
            named[f"key{i}"] = k
        named.update(si)
        for name, part in named.items():
            export_gltf(part, str(g / f"{name}.glb"), unit=Unit.MM, binary=True, linear_deflection=0.02,
                        angular_deflection=0.2)
        (g / "parts.json").write_text(__import__("json").dumps(sorted(named)))
    if "--check" in sys.argv:
        bad = 0
        for pname, part in (("front", fs), ("back", bs), ("door", door)):
            for sname, s in si.items():
                if sname == "cartridge" and pname == "front":
                    continue
                v = (part & s).volume
                if v > 0.01:
                    bad += 1
                    print(f"  overlap: {pname} x {sname}: {v:.2f} mm3")
        v = (fs & bs).volume
        print(f"  front x back: {v:.2f} mm3")
        print("check:", "clean" if bad == 0 else f"{bad} overlaps")


if __name__ == "__main__":
    main()
