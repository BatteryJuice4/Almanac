#!/usr/bin/env python3
"""Sorts firmware/os/tr_keys.c's k_rows by their first text (strcmp order, as its bsearch needs).
tools/reword.py runs it after a rename; run it by hand after adding a row."""
import pathlib
import re

P = pathlib.Path(__file__).resolve().parent.parent / "firmware/os/tr_keys.c"
LIT = r'"(?:[^"\\]|\\.)*"'


def c_bytes(lit):
    """The text's bytes as strcmp sees them (\\" \\n \\t \\\\ undone)."""
    t = lit[1:-1]
    for a, b in (('\\"', '"'), ("\\n", "\n"), ("\\t", "\t"), ("\\\\", "\\")):
        t = t.replace(a, b)
    return t.encode()


def main():
    s = P.read_text(encoding="utf-8")
    start = s.index("k_rows[][2] = {\n") + len("k_rows[][2] = {\n")
    end = s.index("\n};", start)
    rows = re.findall(r"\s*\{(" + LIT + r"),\s*(" + LIT + r")\},", s[start:end])
    rows.sort(key=lambda r: c_bytes(r[0]))
    body = "\n".join(f"    {{{k},\n     {v}}}," for k, v in rows)
    P.write_text(s[:start] + body + s[end:], encoding="utf-8")


if __name__ == "__main__":
    main()
