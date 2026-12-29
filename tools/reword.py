#!/usr/bin/env python3
"""Renames system texts everywhere at once: the English in the code, its row in
assets/lang/strings.tsv (with new translations) and the tests.

    tools/reword.py CHANGES.tsv          apply
    tools/reword.py --dry CHANGES.tsv    only say what would change

CHANGES.tsv: one change a line, tab separated, the old English first, then the new English, then
the new text in each of strings.tsv's other columns in their order (es fr de ja it pt pl uk el).
Lines starting with "# " and empty lines are skipped. With only the two English cells, the new
text must be in strings.tsv already (or made by an earlier line): the old row goes and the code
uses the other text (a merge). \\n in a cell is a new line, as in strings.tsv. An old English
that strings.tsv lacks (a text shown untranslated until now) gets a new row, when the line is whole;
the new English may equal the old (only translations added).

The old English is replaced where it is a whole C string literal ("..."), or a run of pieces
("abc " "def") that joins to it, in firmware/, sim/ and tests/, and in tests/ui/*.txt lines whose command compares a text (TEXT_CMDS). A text found nowhere
is reported: it may be split over lines or built in code, and needs a hand.
Then run tools/trconv.py (this does), rebuild, and run the tests.
"""
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
TSV = ROOT / "assets/lang/strings.tsv"
CODE_DIRS = ["firmware", "sim", "tests/unit", "tests/port"]
TEXT_CMDS = {"cliphas", "filehas", "filelacks", "alert", "term"}  # script commands that hold a shown text


PIECE = re.compile(r'"(?:[^"\\\n]|\\.)*"')
RUN = re.compile(r'"(?:[^"\\\n]|\\.)*"(?:\s*"(?:[^"\\\n]|\\.)*")+')


def c_lit(s):
    """strings.tsv's cell (\\n escaped already) as it is written in C between quotes."""
    return s.replace('"', '\\"')


def main():
    args = sys.argv[1:]
    dry = "--dry" in args
    args = [a for a in args if a != "--dry"]
    if len(args) != 1:
        sys.exit(__doc__)
    changes = []
    for n, line in enumerate(pathlib.Path(args[0]).read_text(encoding="utf-8").splitlines(), 1):
        if not line.strip() or line.startswith("# "):
            continue
        cells = line.split("\t")
        if len(cells) < 2:
            sys.exit(f"{args[0]}:{n}: needs the old and the new English")
        changes.append((n, cells))

    lines = TSV.read_text(encoding="utf-8").splitlines()
    header = next(i for i, l in enumerate(lines) if l and not l.startswith("# "))
    ncol = len(lines[header].split("\t"))
    index = {}
    for i in range(header + 1, len(lines)):
        if lines[i] and not lines[i].startswith("# "):
            index[lines[i].split("\t")[0]] = i
    bad = False
    made = set()  # texts an earlier line makes
    for n, cells in changes:
        old, new = cells[0], cells[1]
        if len(cells) > 2:
            made.add(new)
        if old not in index and len(cells) == 2 and new not in index and new not in made:
            print(f"{args[0]}:{n}: neither text is in strings.tsv: {old!r}")
            bad = True
            continue
        if len(cells) == 2:
            continue  # a merge: checked when applied
        if new != old and new in index:
            print(f"{args[0]}:{n}: already in strings.tsv (give only the two English cells): {new!r}")
            bad = True
            continue
        if len(cells) != ncol + 1:
            print(f"{args[0]}:{n}: {len(cells)} cells, needs {ncol + 1} (the old English, then the row)")
            bad = True
    if bad:
        sys.exit(1)

    files = []
    for d in CODE_DIRS:
        files += [p for p in (ROOT / d).rglob("*") if p.suffix in (".c", ".h") and p.is_file()]
    texts = {p: p.read_text(encoding="utf-8") for p in files}
    scripts = {p: p.read_text(encoding="utf-8") for p in (ROOT / "tests/ui").glob("*.txt")}
    changed = set()
    for n, cells in changes:
        old, new = cells[0], cells[1]
        if len(cells) == 2:
            if new not in index:
                sys.exit(f"{args[0]}:{n}: a merge into a text strings.tsv lacks: {new!r}")
            if old in index:
                lines[index.pop(old)] = None  # the row goes
        elif old not in index:
            lines.append("\t".join(cells[1:]))  # a text new to strings.tsv
            index[new] = len(lines) - 1
        else:
            lines[index[old]] = "\t".join(cells[1:])
            index[new] = index.pop(old)
        if new == old:
            continue
        lo, ln = '"' + c_lit(old) + '"', '"' + c_lit(new) + '"'
        found = 0
        for p, t in texts.items():
            k = t.count(lo)
            if k:
                t = t.replace(lo, ln)
                changed.add(p)
                found += k
            # a text written as pieces over lines ("abc " "def"): the run joined
            if '" "' in t or '"\n' in t:
                out, i, k2 = [], 0, 0
                for m in RUN.finditer(t):
                    pieces = PIECE.findall(m.group(0))
                    if len(pieces) > 1 and "".join(x[1:-1] for x in pieces) == c_lit(old):
                        out.append(t[i:m.start()] + ln)
                        i = m.end()
                        k2 += 1
                if k2:
                    t = "".join(out) + t[i:]
                    changed.add(p)
                    found += k2
            texts[p] = t
        sfound = 0
        for p, t in scripts.items():
            out = []
            for l in t.split("\n"):
                cmd, sep, com = l.partition(" #")
                if old in cmd and cmd.split(" ", 1)[0] in TEXT_CMDS:
                    l = cmd.replace(old, new) + sep + com
                    sfound += 1
                    changed.add(p)
                out.append(l)
            scripts[p] = "\n".join(out)
        note = "" if found else "   <-- NOT FOUND in code"
        print(f"{found:3d} code {sfound:2d} test  {old!r} -> {new!r}{note}")
    if dry:
        return
    for p in changed:
        p.write_text(texts.get(p, scripts.get(p)), encoding="utf-8")
    TSV.write_text("\n".join(l for l in lines if l is not None) + "\n", encoding="utf-8")
    subprocess.run([sys.executable, str(ROOT / "tools/sort_tr_keys.py")], check=True)
    subprocess.run([sys.executable, str(ROOT / "tools/trconv.py")], check=True)


if __name__ == "__main__":
    main()
