"""kisch.py: write KiCad 10 schematic sheets from Python (first drafts of the Almanac boards).

Used by hardware/<board>/gen.py to draw a block's first draft. Once a sheet has been edited in KiCad,
edit the sheet itself; the generator is only how it started (CLAUDE.md §10: verify with kicad-cli).

Coordinates are millimetres, y downward (as in Eeschema); keep them on the 1.27 mm grid.
UUIDs come from names (uuid5), so drawing the same thing twice gives the same file.
"""

import re
import uuid

KICAD_SYM = "/usr/share/kicad/symbols"
NS = uuid.UUID("6f1c2a4e-1d1b-4f53-9a41-0a1a2a3a4a5a")


# Sourcing by reference (LCSC number, MPN, ...), set by a board's generator: it wins over what the block gave, so
# the parts are chosen in one table.
PARTS = {}

def uid(*parts):
    return str(uuid.uuid5(NS, "/".join(str(p) for p in parts)))


def q(s):
    return '"' + str(s).replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


def sexpr_end(s, i):
    """Index just past the balanced s-expression starting at s[i] == '('."""
    depth, inq, esc = 0, False, False
    for j in range(i, len(s)):
        c = s[j]
        if inq:
            if esc:
                esc = False
            elif c == "\\":
                esc = True
            elif c == '"':
                inq = False
        elif c == '"':
            inq = True
        elif c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                return j + 1
    raise ValueError("unbalanced")


def lib_symbol(path, name):
    """The text of a top-level symbol in a .kicad_sym file."""
    s = open(path).read()
    m = re.search(r'\(symbol "%s"\s' % re.escape(name), s)
    if not m:
        raise KeyError(name)
    return s[m.start():sexpr_end(s, m.start())]


def _props(text):
    """{name: full property s-expression} of a symbol's own properties (not its units')."""
    out = {}
    for m in re.finditer(r'\(property "([^"]*)"', text):
        out.setdefault(m.group(1), text[m.start():sexpr_end(text, m.start())])
    return out


def flatten(path, name):
    """A library symbol with any (extends "parent") resolved: the parent's drawing and pins under the
    child's name, with the child's properties."""
    text = lib_symbol(path, name)
    m = re.search(r'\(extends "([^"]*)"\)', text)
    if not m:
        return text
    parent = flatten(path, m.group(1))
    pname = re.match(r'\(symbol "([^"]*)"', parent).group(1)
    out = parent.replace('(symbol "%s"' % pname, '(symbol "%s"' % name, 1)
    out = re.sub(r'\(symbol "%s_(\d+_\d+)"' % re.escape(pname), r'(symbol "%s_\1"' % name, out)
    child = _props(text)
    for key, prop in _props(out).items():
        if key in child:
            out = out.replace(prop, child.pop(key), 1)
    if child:  # properties only the child has
        i = out.index("(property ")
        out = out[:i] + "\n".join(child.values()) + "\n" + out[i:]
    return out


def stock(lib, name):
    return flatten(f"{KICAD_SYM}/{lib}.kicad_sym", name)


def pins_of(text):
    """{number: (x, y, type)} of a symbol's pins, in the symbol's own coordinates (y up)."""
    out = {}
    for m in re.finditer(r"\(pin (\w+) \w+\s*\(at ([-\d.]+) ([-\d.]+) (\d+)\)", text):
        rest = text[m.end():sexpr_end(text, m.start())]
        num = re.search(r'\(number "([^"]*)"', rest).group(1)
        out.setdefault(num, (float(m.group(2)), float(m.group(3)), m.group(1), int(m.group(4))))
    return out


def rename_lib(text, lib_id):
    """A library symbol renamed to lib_id ('lib:name') for a schematic's lib_symbols; its units keep
    their bare names."""
    old = re.match(r'\(symbol "([^"]*)"', text).group(1)
    bare = lib_id.split(":")[1]
    text = text.replace('(symbol "%s"' % old, '(symbol "%s"' % lib_id, 1)
    return re.sub(r'\(symbol "%s_(\d+_\d+)"' % re.escape(old), r'(symbol "%s_\1"' % bare, text)


def fmt(v):
    v = round(v, 4)
    return str(int(v)) if v == int(v) else str(v)


def effects(size=1.27, hide=False, justify=None):
    j = f" (justify {justify})" if justify else ""
    h = " (hide yes)" if hide else ""
    return f"(effects (font (size {size} {size})){j}{h})"


class Sheet:
    def __init__(self, name, project, path, title="", page=1, paper="A3"):
        self.name, self.project, self.path = name, project, path  # path: "/root-uuid[/sheet-uuid]"
        self.title, self.page, self.paper = title, page, paper
        self.uuid = uid(project, name)
        self.libs = {}  # lib_id -> (text, pins)
        self.items = []
        self.pwr_n = 0
        self.rev, self.date, self.comments = "", "", []

    def use(self, lib_id, text):
        if lib_id not in self.libs:
            self.libs[lib_id] = (rename_lib(text, lib_id), pins_of(text))
        return self.libs[lib_id][1]

    def pin_at(self, lib_id, at, num, rot=0):
        """Where pin num of a symbol placed at `at` (rotation rot) is on the sheet."""
        x, y = self.libs[lib_id][1][num][:2]
        for _ in range(rot // 90):
            x, y = -y, x
        return (at[0] + x, at[1] - y)

    def symbol(self, lib_id, ref, value, at, rot=0, footprint="", props=None, in_bom=True, on_board=True,
               ref_at=None, val_at=None, hide_val=False, dnp=False):
        props = {**(props or {}), **PARTS.get(ref, {})}
        # A later board reusing an earlier one's block can change a part through PARTS: "_footprint", "_value",
        # "_on_board", "_in_bom", "_dnp" (Rev 1 over Rev 0's sheets).
        footprint = props.pop("_footprint", footprint)
        value = props.pop("_value", value)
        on_board = props.pop("_on_board", on_board)
        in_bom = props.pop("_in_bom", in_bom)
        dnp = props.pop("_dnp", dnp)
        key = ref
        pins = self.libs[lib_id][1]
        if not footprint:  # the library symbol's own, so a placed part never hides it with an empty one
            m = re.search(r'\(property "Footprint" "([^"]*)"', self.libs[lib_id][0])
            footprint = m.group(1) if m else ""
        u = uid(self.project, self.name, "sym", key)
        rx, ry = ref_at or (at[0] + 2.54, at[1] - 1.27)
        vx, vy = val_at or (at[0] + 2.54, at[1] + 1.27)
        hide_ref = ref.startswith("#")
        fa = rot % 180  # field text reads left to right: KiCad turns a field with its symbol
        lines = [
            "(symbol",
            f"  (lib_id {q(lib_id)})",
            f"  (at {fmt(at[0])} {fmt(at[1])} {rot})",
            "  (unit 1)",
            "  (exclude_from_sim no)",
            f"  (in_bom {'yes' if in_bom else 'no'})",
            f"  (on_board {'yes' if on_board else 'no'})",
            f"  (dnp {'yes' if dnp else 'no'})",
            f"  (uuid {q(u)})",
            f"  (property \"Reference\" {q(ref)} (at {fmt(rx)} {fmt(ry)} {fa}) {effects(hide=hide_ref, justify='left')})",
            f"  (property \"Value\" {q(value)} (at {fmt(vx)} {fmt(vy)} {fa}) {effects(hide=hide_val, justify='left')})",
            f"  (property \"Footprint\" {q(footprint)} (at {fmt(at[0])} {fmt(at[1])} 0) {effects(hide=True)})",
            f"  (property \"Datasheet\" {q(props.pop('Datasheet', '~'))} (at {fmt(at[0])} {fmt(at[1])} 0) {effects(hide=True)})",
        ]
        for k, v in props.items():
            lines.append(f"  (property {q(k)} {q(v)} (at {fmt(at[0])} {fmt(at[1])} 0) {effects(hide=True)})")
        for num in pins:
            lines.append(f"  (pin {q(num)} (uuid {q(uid(u, 'pin', num))}))")
        lines.append(f"  (instances (project {q(self.project)} (path {q(self.path)} (reference {q(ref)}) (unit 1))))")
        lines.append(")")
        self.items.append("\n".join(lines))
        return u

    def power(self, lib_id, at, rot=0):
        self.pwr_n += 1
        name = lib_id.split(":")[1]
        ref = f"#PWR{self.page:02d}{self.pwr_n:02d}" if name != "PWR_FLAG" else f"#FLG{self.page:02d}{self.pwr_n:02d}"
        below = name in ("GND",)
        val_at = (at[0], at[1] + (3.81 if below else -3.81))
        self.items.append(self._power_text(lib_id, ref, name, at, rot, val_at))

    def _power_text(self, lib_id, ref, value, at, rot, val_at):
        u = uid(self.project, self.name, "pwr", ref)
        return "\n".join([
            "(symbol",
            f"  (lib_id {q(lib_id)})",
            f"  (at {fmt(at[0])} {fmt(at[1])} {rot})",
            "  (unit 1)",
            "  (exclude_from_sim no)",
            "  (in_bom yes)",
            "  (on_board yes)",
            "  (dnp no)",
            f"  (uuid {q(u)})",
            f"  (property \"Reference\" {q(ref)} (at {fmt(at[0])} {fmt(at[1])} 0) {effects(hide=True)})",
            f"  (property \"Value\" {q(value)} (at {fmt(val_at[0])} {fmt(val_at[1])} 0) {effects()})",
            f"  (property \"Footprint\" \"\" (at {fmt(at[0])} {fmt(at[1])} 0) {effects(hide=True)})",
            f"  (property \"Datasheet\" \"\" (at {fmt(at[0])} {fmt(at[1])} 0) {effects(hide=True)})",
            f"  (pin \"1\" (uuid {q(uid(u, 'pin'))}))",
            f"  (instances (project {q(self.project)} (path {q(self.path)} (reference {q(ref)}) (unit 1))))",
            ")",
        ])

    def outward(self, lib_id, num, rot=0):
        """The direction (dx, dy, label rotation) pointing away from a placed symbol's pin."""
        a = (self.libs[lib_id][1][num][3] + rot + 180) % 360
        return {0: (1, 0, 0), 90: (0, -1, 90), 180: (-1, 0, 180), 270: (0, 1, 270)}[a]

    def term(self, lib_id, at, num, kind, name=None, rot=0, length=2.54, shape="bidirectional"):
        """Ends a pin: a short wire out of it, then a power symbol ('gnd', '3v3'), a local label
        ('label'), a global label ('glabel'), nothing ('wire': join the end yourself) or a no-connect flag
        ('nc', no wire). Returns the end."""
        p = self.pin_at(lib_id, at, num, rot)
        if kind == "nc":
            self.no_connect(p)
            return p
        dx, dy, lrot = self.outward(lib_id, num, rot)
        e = (round((p[0] + dx * length) / 1.27) * 1.27, round((p[1] + dy * length) / 1.27) * 1.27)
        self.wire(p, e)
        if kind == "gnd":
            self.power("power:GND", e)
        elif kind == "3v3":
            self.power("power:+3V3", e)
        elif kind == "label":
            self.label(name, e, lrot)
        elif kind == "glabel":
            self.glabel(name, e, lrot, shape)
        elif kind == "wire":  # the stub alone: the caller joins its end to something
            pass
        elif kind == "flag":  # a local label with a power flag (a net no part drives as a source)
            self.label(name, e, lrot)
            self.power("power:PWR_FLAG", e, rot=180 if dy > 0 else 0)
        else:
            raise ValueError(kind)
        return e

    def wire(self, *pts):
        for a, b in zip(pts, pts[1:]):
            u = uid(self.project, self.name, "wire", a, b)
            self.items.append(
                f"(wire (pts (xy {fmt(a[0])} {fmt(a[1])}) (xy {fmt(b[0])} {fmt(b[1])}))"
                f" (stroke (width 0) (type default)) (uuid {q(u)}))")

    def junction(self, at):
        u = uid(self.project, self.name, "junction", at)
        self.items.append(f"(junction (at {fmt(at[0])} {fmt(at[1])}) (diameter 0) (color 0 0 0 0) (uuid {q(u)}))")

    def no_connect(self, at):
        u = uid(self.project, self.name, "nc", at)
        self.items.append(f"(no_connect (at {fmt(at[0])} {fmt(at[1])}) (uuid {q(u)}))")

    def label(self, name, at, rot=0):
        u = uid(self.project, self.name, "label", name, at)
        just = "right" if rot in (180, 270) else "left"
        self.items.append(f"(label {q(name)} (at {fmt(at[0])} {fmt(at[1])} {rot}) "
                          f"(effects (font (size 1.27 1.27)) (justify {just} bottom)) (uuid {q(u)}))")

    def glabel(self, name, at, rot=0, shape="bidirectional"):
        """A global label whose connection point is `at`; rot 0: the label extends to the right, 180: to
        the left, 90: up, 270: down."""
        u = uid(self.project, self.name, "glabel", name, at)
        just = "right" if rot in (180, 270) else "left"  # 270 + right: hangs down from `at`
        self.items.append(
            f"(global_label {q(name)} (shape {shape}) (at {fmt(at[0])} {fmt(at[1])} {rot}) (fields_autoplaced yes)"
            f" (effects (font (size 1.27 1.27)) (justify {just})) (uuid {q(u)})"
            f" (property \"Intersheetrefs\" \"${{INTERSHEET_REFS}}\" (at {fmt(at[0])} {fmt(at[1])} 0)"
            f" {effects(hide=True)}))")

    def text(self, body, at, size=1.27):
        u = uid(self.project, self.name, "text", at)
        self.items.append(f"(text {q(body)} (exclude_from_sim no) (at {fmt(at[0])} {fmt(at[1])} 0)"
                          f" (effects (font (size {size} {size})) (justify left top)) (uuid {q(u)}))")

    def sheet(self, name, file, at, size, page):
        """A hierarchical sheet symbol (on the root sheet)."""
        u = uid(self.project, "sheet", name)
        self.items.append("\n".join([
            f"(sheet (at {fmt(at[0])} {fmt(at[1])}) (size {fmt(size[0])} {fmt(size[1])})",
            "  (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (fields_autoplaced yes)",
            "  (stroke (width 0.1524) (type solid)) (fill (color 0 0 0 0.0000))",
            f"  (uuid {q(u)})",
            f"  (property \"Sheetname\" {q(name)} (at {fmt(at[0])} {fmt(at[1] - 0.7116)} 0)"
            f" (effects (font (size 1.27 1.27)) (justify left bottom)))",
            f"  (property \"Sheetfile\" {q(file)} (at {fmt(at[0])} {fmt(at[1] + size[1] + 0.5844)} 0)"
            f" (effects (font (size 1.27 1.27)) (justify left top)))",
            f"  (instances (project {q(self.project)} (path {q(self.path)} (page {q(page)}))))",
            ")",
        ]))
        return u

    def write(self, file, root=False):
        tb = [f"  (title {q(self.title)})"]
        if self.date:
            tb.append(f"  (date {q(self.date)})")
        if self.rev:
            tb.append(f"  (rev {q(self.rev)})")
        tb.append('  (company "Almanac")')
        for i, c in enumerate(self.comments, 1):
            tb.append(f"  (comment {i} {q(c)})")
        out = [
            "(kicad_sch",
            "  (version 20250114)",
            '  (generator "eeschema")',
            '  (generator_version "10.0")',
            f"  (uuid {q(self.uuid)})",
            f"  (paper {q(self.paper)})",
            "  (title_block\n" + "\n".join(tb) + "\n  )",
            "  (lib_symbols",
        ]
        for lib_id, (text, _) in self.libs.items():
            out.append(text)
        out.append("  )")
        out.extend(self.items)
        if root:
            out.append('  (sheet_instances (path "/" (page "1")))')
        out.append("  (embedded_fonts no)")
        out.append(")")
        with open(file, "w") as f:
            f.write("\n".join(out) + "\n")


def make_ic(name, ref, footprint, datasheet, description, left=(), right=(), top=(), bottom=(), width=None,
            keywords=""):
    """A plain box symbol for a library: pins given as (number, name, type) lists per side, top to
    bottom (left, right) or left to right (top, bottom); None leaves a gap. Pins are 2.54 mm long on a
    2.54 mm pitch; the box is sized to fit."""
    pitch, plen = 2.54, 2.54
    rows = max(len(left), len(right), 1)
    longest = max([len(p[1]) for p in list(left) + list(right) if p] + [2])
    cols = max(len(top), len(bottom), 1)
    w = width or max(round((longest * 1.27 * 2 + 5.08) / 2.54) * 2.54, (cols + 1) * pitch)
    h = (rows + 1) * pitch
    hw, hh = w / 2, h / 2
    hw = round(hw / 1.27) * 1.27
    hh = round(hh / 1.27) * 1.27
    pins = []

    def pin(num, pname, typ, x, y, ang, hide=False):
        pins.append(
            f'(pin {typ} line (at {fmt(x)} {fmt(y)} {ang}) (length {plen}){" (hide yes)" if hide else ""}'
            f' (name {q(pname)} (effects (font (size 1.27 1.27))))'
            f' (number {q(num)} (effects (font (size 1.27 1.27)))))')

    def side(lst, n_slots):
        start = (n_slots - 1) * pitch / 2
        return [(p, round((start - i * pitch) / 1.27) * 1.27) for i, p in enumerate(lst)]

    for p, y in side(left, rows):
        if p:
            pin(p[0], p[1], p[2], -hw - plen, y, 0)
    for p, y in side(right, rows):
        if p:
            pin(p[0], p[1], p[2], hw + plen, y, 180)
    for p, x in side(top, cols):
        if p:
            pin(p[0], p[1], p[2], -x, hh + plen, 270)
    for p, x in side(bottom, cols):
        if p:
            pin(p[0], p[1], p[2], -x, -hh - plen, 90)
    props = [
        ("Reference", ref, -hw, hh + 1.27, False, "left"),
        ("Value", name, hw, hh + 1.27, False, "right"),
        ("Footprint", footprint, 0, -hh - 5.08, True, None),
        ("Datasheet", datasheet, 0, -hh - 7.62, True, None),
        ("Description", description, 0, -hh - 10.16, True, None),
        ("ki_keywords", keywords, 0, 0, True, None),
    ]
    out = [f"(symbol {q(name)}", "  (pin_names (offset 1.016))", "  (exclude_from_sim no) (in_bom yes) (on_board yes)"]
    for k, v, x, y, hide, just in props:
        out.append(f"  (property {q(k)} {q(v)} (at {fmt(x)} {fmt(y)} 0) {effects(hide=hide, justify=just)})")
    out.append(f'  (symbol "{name}_0_1" (rectangle (start {fmt(-hw)} {fmt(hh)}) (end {fmt(hw)} {fmt(-hh)})'
               ' (stroke (width 0.254) (type default)) (fill (type background))))')
    out.append(f'  (symbol "{name}_1_1"\n    ' + "\n    ".join(pins) + "\n  )")
    out.append("  (embedded_fonts no)\n)")
    return "\n".join(out)
