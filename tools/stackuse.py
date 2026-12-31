#!/usr/bin/env python3
"""The most stack each task's code can use, from the compiler's call graph (2026-12-31).

Build the firmware with -DPDA_STACK_REPORT=ON (gcc's -fcallgraph-info=su: a .ci file beside each
object, every function's frame and its calls), then:

    tools/stackuse.py build-stack            # each task: worst case against its stack
    tools/stackuse.py build-stack --top 25   # and the 25 biggest frames
    tools/stackuse.py build-stack --path ui  # the deepest chain of calls of one task

The tasks are found in the source: every port_task("name", fn, arg, SIZE, ...) and
hal_worker_start("name", fn, arg, SIZE) (a worker: hal_common.c's worker_task, then fn), SIZE read
from a #define in that file or the port's port_cfg.h. The worst case is the deepest chain of calls
from the task's function. It is a figure to compare, not a promise:

- calls through a pointer (an app's handle(), a Lua C function, a callback) are not followed: the
  chain shows where they are, and their own worst cases must be added by hand where they matter;
- a frame whose size depends on the data ("dynamic", a variable-length array or alloca) counts as
  its fixed part only;
- recursion (Lua, the JSON reader's nesting) is cut where it repeats and marked;
- functions without a .ci (the C library, assembly) count as 0 and are listed as unknown.

The console's `stacks` command gives what each task really used on the device.
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FW = os.path.join(ROOT, "firmware")

NODE = re.compile(r'node: \{ title: "([^"]+)" label: "([^"]*)"')
EDGE = re.compile(r'edge: \{ sourcename: "([^"]+)" targetname: "([^"]+)"')
FRAME = re.compile(r"\\n(\d+) bytes \(([a-z ,]+)\)")


def short(title):
    """A static function is named by its file's whole path: by the file's name only, as in the source."""
    if "/" in title and ":" in title:
        path, _, fn = title.rpartition(":")
        return os.path.basename(path) + ":" + fn
    return title


def read_graph(build):
    frames, kinds, calls, where = {}, {}, {}, {}
    count = 0
    for d, _, files in os.walk(build):
        for f in files:
            if not f.endswith(".ci"):
                continue
            count += 1
            with open(os.path.join(d, f), errors="replace") as h:
                for line in h:
                    m = NODE.search(line)
                    if m:
                        title, label = m.groups()
                        title = short(title)
                        fm = FRAME.search(label)
                        if fm:
                            frames[title] = int(fm.group(1))
                            kinds[title] = fm.group(2)
                            parts = label.split("\\n")
                            where[title] = os.path.relpath(parts[1], ROOT) if len(parts) > 1 and parts[1].startswith("/") else (parts[1] if len(parts) > 1 else "")
                        continue
                    m = EDGE.search(line)
                    if m:
                        calls.setdefault(short(m.group(1)), []).append(short(m.group(2)))
    return count, frames, kinds, calls, where


def find_tasks(port):
    """(name, function, file, stack bytes) for every task the firmware starts."""
    cfg = {}
    with open(os.path.join(FW, "port", port, "port_cfg.h")) as h:
        for m in re.finditer(r"#define\s+(\w+)\s+\(?([\d\su*]+)\)?", h.read()):
            cfg[m.group(1)] = m.group(2)
    tasks = []
    pat = re.compile(r'(port_task|hal_worker_start)\(\s*"([^"]+)"\s*,\s*(\w+)\s*,\s*[^,]+,\s*([\w() *u]+?)\s*[,)]')
    for d, _, files in os.walk(FW):
        if os.sep + "port" + os.sep in d + os.sep and os.sep + port not in d and "common" not in d:
            continue  # other chips' ports
        for f in files:
            if not f.endswith(".c"):
                continue
            path = os.path.join(d, f)
            with open(path, errors="replace") as h:
                src = h.read()
            defs = dict(cfg)
            for m in re.finditer(r"#define\s+(\w+)\s+\(?([\d\su*]+)\)?", src):
                defs[m.group(1)] = m.group(2)
            for m in pat.finditer(src):
                kind, name, fn, size = m.groups()
                if fn == "fn":  # hal_common.c's own port_task(name, worker_task, ...) inside hal_worker_start
                    continue
                expr = defs.get(size.strip(), size)
                try:
                    nbytes = int(eval(expr.replace("u", ""), {}))  # numbers and * only
                except Exception:
                    nbytes = 0
                tasks.append((name, fn, f, nbytes, kind == "hal_worker_start"))
    return tasks


class Walker:
    """Worst chains over the call graph. Functions that call each other round (recursion) are taken
    together as one group, its biggest frame counted once and marked: the rest has no loops, so each
    function's worst chain is worked out once (memo), deepest calls first."""

    def __init__(self, frames, kinds, calls):
        self.frames, self.kinds, self.calls = frames, kinds, calls
        self.group, self.members = self.groups()
        self.memo = {}

    def groups(self):
        # Tarjan's strongly connected components, without recursion (the graph is deep)
        index, low, on, stack, group, members = {}, {}, set(), [], {}, []
        nodes = set(self.calls) | set(self.frames)
        for cs in self.calls.values():
            nodes.update(cs)
        n = 0
        for root in nodes:
            if root in index:
                continue
            work = [(root, iter(self.calls.get(root, ())))]
            index[root] = low[root] = n
            n += 1
            stack.append(root)
            on.add(root)
            while work:
                v, it = work[-1]
                for w in it:
                    if w not in index:
                        index[w] = low[w] = n
                        n += 1
                        stack.append(w)
                        on.add(w)
                        work.append((w, iter(self.calls.get(w, ()))))
                        break
                    if w in on:
                        low[v] = min(low[v], index[w])
                else:
                    work.pop()
                    if work:
                        low[work[-1][0]] = min(low[work[-1][0]], low[v])
                    if low[v] == index[v]:
                        g = []
                        while True:
                            w = stack.pop()
                            on.discard(w)
                            group[w] = len(members)
                            g.append(w)
                            if w == v:
                                break
                        members.append(g)
        return group, members

    def worst(self, fn):
        """(bytes, chain, notes) of the deepest chain from fn."""
        g = self.group.get(fn)
        if g is None:
            return 0, [fn], {"unknown"}
        if g in self.memo:
            return self.memo[g]
        # the groups below fn first, without Python's recursion (deep chains)
        order, seen, todo = [], set(), [g]
        while todo:
            x = todo[-1]
            if x in seen:
                todo.pop()
                if x not in self.memo and x not in order:
                    order.append(x)
                continue
            seen.add(x)
            for m in self.members[x]:
                for c in self.calls.get(m, ()):
                    cg = self.group.get(c)
                    if cg is not None and cg != x and cg not in seen and cg not in self.memo:
                        todo.append(cg)
        for x in order:
            ms = self.members[x]
            notes = set()
            if len(ms) > 1 or any(m in self.calls.get(m, ()) for m in ms):
                notes.add("recursion")
            top = max(ms, key=lambda m: self.frames.get(m, 0))
            own = self.frames.get(top, 0)
            for m in ms:
                if m not in self.frames and m != "__indirect_call":
                    notes.add("unknown")
                if "dynamic" in self.kinds.get(m, ""):
                    notes.add("dynamic")
            best, chain = 0, []
            for m in ms:
                for c in self.calls.get(m, ()):
                    if c == "__indirect_call":
                        notes.add("pointer")
                        continue
                    cg = self.group[c]
                    if cg == x:
                        continue
                    b, ch, n = self.memo[cg]
                    notes |= n
                    if b > best:
                        best, chain = b, ch
            label = top + (" (recursion: counted once)" if "recursion" in notes and len(ms) > 1 else "")
            self.memo[x] = (own + best, [label] + chain, notes)
        return self.memo[g]


def resolve(name, file, frames, calls):
    for t in (f"{file}:{name}", name):
        if t in frames or t in calls:
            return t
    for t in frames:  # a static function renamed by gcc (name.isra.0, name.constprop.0)
        if t.startswith(f"{file}:{name}."):
            return t
    return name


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("build", help="a firmware build made with -DPDA_STACK_REPORT=ON")
    ap.add_argument("--port", default="rp2350")
    ap.add_argument("--top", type=int, default=0, help="also list the N biggest frames")
    ap.add_argument("--path", help="the deepest chain of calls of this task (its name)")
    a = ap.parse_args()
    count, frames, kinds, calls, where = read_graph(a.build)
    if not count:
        sys.exit(f"no .ci files in {a.build}: build with -DPDA_STACK_REPORT=ON")
    w = Walker(frames, kinds, calls)
    worker = resolve("worker_task", "hal_common.c", frames, calls)
    print(f"{count} files, {len(frames)} functions\n")
    print(f"{'task':<10} {'file':<22} {'stack':>7} {'worst':>7} {'left':>7}  notes")
    bad = 0
    for name, fn, file, size, is_worker in sorted(find_tasks(a.port)):
        root = resolve(fn, file, frames, calls)
        if root not in frames:
            print(f"{name:<10} {file:<22} {size or '?':>7} {'':>7} {'':>7}  not in this build")
            continue
        b, chain, notes = w.worst(root)
        if is_worker:  # the worker's own loop, then fn
            wb, wch, wn = w.worst(worker)
            b, chain, notes = b + frames.get(worker, 0), [worker] + chain, notes | {"pointer"}
        left = size - b if size else None
        flag = ""
        if left is not None and left < max(256, size // 8):  # (an eighth of it, or 256 bytes)
            flag, bad = "  TOO LITTLE LEFT", bad + 1
        nn = ", ".join(sorted(notes))
        print(f"{name:<10} {file:<22} {size or '?':>7} {b:>7} {left if left is not None else '?':>7}  {nn}{flag}")
        if a.path == name:
            print("\n  " + "\n  ".join(f"{frames.get(c.split(' ')[0], 0):>6}  {c}  {where.get(c.split(' ')[0], '')}" for c in chain) + "\n")
    print("\nnotes: pointer = calls through pointers not followed; dynamic = a frame sized by the data;")
    print("recursion = cut where it repeats; unknown = no call graph (library, assembly)")
    if a.top:
        print(f"\nthe {a.top} biggest frames:")
        for t, n in sorted(frames.items(), key=lambda x: -x[1])[: a.top]:
            print(f"{n:>7}  {t}  {where.get(t, '')}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
