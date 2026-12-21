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


def stock(lib, name):
    return lib_symbol(f"{KICAD_SYM}/{lib}.kicad_sym", name)


def pins_of(text):
    """{number: (x, y, type)} of a symbol's pins, in the symbol's own coordinates (y up)."""
    out = {}
    for m in re.finditer(r"\(pin (\w+) \w+\s*\(at ([-\d.]+) ([-\d.]+) (\d+)\)", text):
        rest = text[m.end():sexpr_end(text, m.start())]
        num = re.search(r'\(number "([^"]*)"', rest).group(1)
        out.setdefault(num, (float(m.group(2)), float(m.group(3)), m.group(1)))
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
        x, y, _ = self.libs[lib_id][1][num]
        for _ in range(rot // 90):
            x, y = -y, x
        return (at[0] + x, at[1] - y)

    def symbol(self, lib_id, ref, value, at, rot=0, footprint="", props=None, in_bom=True, on_board=True,
               ref_at=None, val_at=None, hide_val=False, dnp=False):
        props = props or {}
        key = ref
        pins = self.libs[lib_id][1]
        u = uid(self.project, self.name, "sym", key)
        rx, ry = ref_at or (at[0] + 2.54, at[1] - 1.27)
        vx, vy = val_at or (at[0] + 2.54, at[1] + 1.27)
        hide_ref = ref.startswith("#")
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
            f"  (property \"Reference\" {q(ref)} (at {fmt(rx)} {fmt(ry)} 0) {effects(hide=hide_ref, justify='left')})",
            f"  (property \"Value\" {q(value)} (at {fmt(vx)} {fmt(vy)} 0) {effects(hide=hide_val, justify='left')})",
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
        just = "right" if rot == 180 else "left"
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
