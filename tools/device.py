#!/usr/bin/env python3
"""Make and check a device's folder (docs/porting.md "A new device").

  tools/device.py new mypda            ask a few questions, then write firmware/devices/mypda/
  tools/device.py check mypda          find mistakes before anything is built or connected
  tools/device.py check                the same for every device
  tools/device.py show mypda           its parts, and what is on each pin
  tools/device.py parts [chip]         every part there is, and what it needs
  tools/device.py run mypda [...]      the simulator, with this device's screen and features
                                       (more words are handed on to it)

<device> is a folder in firmware/devices/, or the path of one kept somewhere else. `new` also
takes its answers as options, see `new --help`.

Nothing about the parts is written here: they say what they need at the top of their files
("pins.h:"), firmware/parts.cmake and the port's parts.cmake say which there are, and
firmware/port/<chip>/pins.json what the chip's pins can do.
"""
import argparse
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FW = ROOT / "firmware"
DEVICES = FW / "devices"

# The kinds in a part's "pins.h:" list. A `?` after one: it may be left out.
PIN_KINDS = {"out", "in", "wake", "pwm", "adc", "spi.sck", "spi.mosi", "spi.miso", "uart.tx",
             "uart.rx", "i2c.sda", "i2c.scl", "sout.clk", "sout.data", "i2s.bclk", "i2s.lrclk",
             "i2s.data"}
UNIT_KINDS = {"spi": "spi", "uart": "uart", "i2cbus": "i2c"}  # which block of the chip
OTHER_KINDS = {"value", "i2c", "tca", "keys"}
# What a part's group of functions is called as a feature (pda.h), for the simulator.
GROUP_FEATURES = {"wifi": ["wifi"], "bt": ["bluetooth"], "nfc": ["nfc"], "ir": ["remote"],
                  "irda": ["irbeam"], "touch": ["touch"], "light": ["light"], "buzzer": ["sound"], "vibrate": ["vibrate"], "card": ["card"],
                  "modules": ["modules"]}


class Bad(Exception):
    pass


# ---- What there is ---------------------------------------------------------------------------

class Need:
    def __init__(self, name, kind, default, instead, about, args=""):
        self.name, self.default, self.instead, self.about = name, default, instead, about
        self.optional = kind.endswith("?")
        self.kind = kind.rstrip("?")
        self.args = args  # "(on)" for a macro with an argument


def needs_of(path):
    """The list "pins.h:" in a file's first comment."""
    out, on = [], False
    for line in path.read_text().split("*/")[0].splitlines():
        if re.match(r" \* pins\.h:\s*$", line):
            on = True
            continue
        m = re.match(r" \*   ([A-Z][A-Z0-9_]+)(\(\w+\))?\s+([a-z0-9.]+\??)(?:\s+(.*))?$", line)
        if on and m:
            name, args, kind, rest = m.groups()
            if kind.rstrip("?") not in PIN_KINDS | OTHER_KINDS | set(UNIT_KINDS):
                raise Bad(f"{path.name}: {name}: no kind called '{kind}'")
            default = instead = None
            rest = rest or ""
            if rest.startswith("="):
                default, _, rest = rest[1:].partition("   ")
            elif rest.startswith("!"):
                instead, _, rest = rest[1:].partition(" ")
            out.append(Need(name, kind, default and default.strip(), instead, rest.strip(),
                            args or ""))
        elif on and re.match(r" \*\s{6,}\S", line):
            continue  # the last entry's description, carried on
        elif on:
            break
    return out


class Part:
    def __init__(self, name, fields, here):
        self.name = name
        self.gives = fields.get("GIVES", [])
        self.with_ = fields.get("WITH", [])
        self.drv = "DRV" in fields
        files = [Path(re.sub(r"\$\{PDA_FW_DIR\}", str(FW), re.sub(r"\$\{PDA_RP\}|\$\{CMAKE_CURRENT_LIST_DIR\}", str(here), s)))
                 for s in fields.get("SOURCES", [])]
        self.file = files[0]
        self.needs = needs_of(self.file) if self.file.exists() else []
        self.about = " ".join(fields.get("ABOUT", [name]))


def read_parts(path):
    text = re.sub(r"#.*", "", path.read_text()) if path.exists() else ""
    parts = {}
    for body in re.findall(r'pda_part\(((?:"[^"]*"|[^()"])*)\)', text):
        fields, key = {}, None
        for w in shlex.split(body):
            if w in ("NAME", "ABOUT", "GIVES", "DRV", "SOURCES", "INCLUDES", "WITH"):
                key = w
                fields[key] = []
            elif key:
                fields[key].append(w)
        if fields.get("NAME") and fields.get("SOURCES"):
            parts[fields["NAME"][0]] = Part(fields["NAME"][0], fields, path.parent)
    return parts


class Chip:
    def __init__(self, name):
        self.name, self.dir = name, FW / "port" / name
        if not self.dir.is_dir():
            raise Bad(f"no chip called '{name}': firmware/port/ has {', '.join(chips())}")
        f = self.dir / "pins.json"
        self.info = json.loads(f.read_text()) if f.exists() else None
        self.parts = {**read_parts(FW / "parts.cmake"), **read_parts(self.dir / "parts.cmake")}
        for p in (self.info or {}).get("lacks", []):
            self.parts.pop(p, None)
        own = {p.file.resolve() for p in self.parts.values()}
        self.needs = []  # what the port itself needs, whatever the parts
        for c in sorted(self.dir.glob("*.c")):
            if c.resolve() not in own:
                self.needs += needs_of(c)

    def board(self, name):
        return (self.info or {}).get("boards", {}).get(name, {})

    def pins_for(self, function):
        """The pins that can do it, or None: any."""
        return (self.info or {}).get("functions", {}).get(function)


def chips():
    return sorted(d.name for d in (FW / "port").iterdir()
                  if (d / "port_cfg.h").exists() and d.name != "template")


# ---- A device --------------------------------------------------------------------------------

def cmake_sets(path):
    """The set(NAME words...) lines of a device.cmake, included ones first."""
    text = re.sub(r"#.*", "", path.read_text())
    out = {}
    for inc in re.findall(r"include\(\$\{CMAKE_CURRENT_LIST_DIR\}/([^)\s]+)\)", text):
        out.update(cmake_sets((path.parent / inc).resolve()))
    for name, words in re.findall(r"\bset\(\s*(\w+)\s+([^()]*)\)", text):
        out[name] = words.split()
    # list(REMOVE_ITEM ...) / list(APPEND ...) on what an included file set (rev1 drops a part)
    for op, name, words in re.findall(r"\blist\(\s*(REMOVE_ITEM|APPEND)\s+(\w+)\s+([^()]*)\)", text):
        have = out.get(name, [])
        out[name] = ([w for w in have if w not in words.split()] if op == "REMOVE_ITEM"
                     else have + words.split())
    return out


class Device:
    def __init__(self, where):
        self.dir = DEVICES / where if (DEVICES / where / "device.cmake").exists() else Path(where)
        if not (self.dir / "device.cmake").exists():
            have = sorted(d.name for d in DEVICES.iterdir() if (d / "device.cmake").exists())
            raise Bad(f"no device '{where}': firmware/devices/ has {', '.join(have)}")
        self.name = self.dir.resolve().name
        s = cmake_sets(self.dir / "device.cmake")
        self.sets = s
        self.chip = Chip((s.get("PDA_CHIP") or ["(none)"])[0])
        self.board = (s.get("PDA_CHIP_BOARD") or [""])[0]
        self.psram = int((s.get("PDA_DEVICE_PSRAM_MB") or ["8"])[0])
        self.parts = s.get("PDA_PARTS", [])
        self.needs = [(None, n) for n in self.chip.needs]
        for p in self.parts:
            if p in self.chip.parts:
                self.needs += [(p, n) for n in self.chip.parts[p].needs]
        self.values, self.defined, self.keys = self.read_pins()
        self.serial = self.read_serial()

    def read_pins(self):
        """What the C preprocessor makes of each name in pins.h: (values, defined, buttons)."""
        src = '#include "pins.h"\n#define AS_KEY(pin, key) @key pin key @end\n'
        names = {n.name: n.args for _, n in self.needs}
        names["XPIN_I2C_ADDR"] = ""  # an expander for PORT_XPIN pins
        names.update({alt: "" for _, n in self.needs if n.instead for alt in n.instead.split("|")})
        for name, args in sorted(names.items()):
            # the name in quotes, so it isn't replaced itself
            src += f'#ifdef {name}\n@def "{name}"\n'
            if name == "KEYS_GPIO":
                src += "KEYS_GPIO(AS_KEY)\n"
            elif not args:
                src += f'@val "{name}" = {name} @end\n'
            src += "#endif\n"
        cc = os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cc:
            raise Bad("a C compiler is needed to read pins.h (cc, gcc or clang)")
        dirs = [self.dir, self.chip.dir, FW, FW / "hal", ROOT / "sdk/include"]
        dirs += sorted((ROOT / "third_party").glob("*/include"))
        r = subprocess.run([cc, "-E", "-P", *[f"-I{d}" for d in dirs], "-x", "c", "-"], input=src,
                           capture_output=True, text=True)
        if r.returncode:
            raise Bad(f"{self.name}: pins.h can't be read:\n{r.stderr.strip()}")
        text = re.sub(r"\s+", " ", r.stdout)
        return ({k: v.strip() for k, v in re.findall(r'@val "(\w+)" = (.*?)@end', text)},
                set(re.findall(r'@def "(\w+)"', text)),
                [(a.strip(), b) for a, b in re.findall(r"@key (.+?) (\w+) @end", text)])

    def read_serial(self):
        """The parts in device.c (drivers/parts_serial.h): [(name, {field: value}, features)]."""
        f = self.dir / "device.c"
        if "parts_serial" not in self.parts or not f.exists():
            return []
        text = re.sub(r"/\*.*?\*/|//[^\n]*", "", f.read_text(), flags=re.S)
        out = []
        for m in re.finditer(r"\.name\s*=\s*\"([^\"]*)\"", text):
            end = text.find(".name", m.end())
            one = text[m.start():end if end > 0 else len(text)]
            fields = {k: v for k, v in re.findall(r"\.(pwr|irq|tx|rx|unit)\s*=\s*(\w+)", one)}
            out.append((m.group(1), fields, [x.lower() for x in re.findall(r"PDA_FEAT_(\w+)", one)]))
        return out


XPIN_BASE = 100  # hal/port.h PORT_XPIN_BASE: pins from here are an I2C expander's


def number(text):
    try:
        return int(text.strip("() ").rstrip("uUlL"), 0)
    except (ValueError, AttributeError):
        pass
    # PORT_XPIN(n) as the preprocessor leaves it: (100 + (n))
    m = re.fullmatch(r"\(*\s*(\d+)\s*\+\s*\(*\s*(\d+)\s*\)*", (text or "").strip())
    return int(m.group(1)) + int(m.group(2)) if m else None


def use_pins(dev):
    """[(pin, what, kind, part, unit)] for everything that is on a pin."""
    out = []
    units = {}
    for part, n in dev.needs:
        if n.kind in UNIT_KINDS and n.name in dev.values:
            units[(part, UNIT_KINDS[n.kind])] = number(dev.values[n.name])
    seen = set()
    for part, n in dev.needs:
        if n.kind in PIN_KINDS and n.name in dev.values:
            if n.name in seen:
                continue  # two parts that share a line use the same name
            seen.add(n.name)
            fam = n.kind.partition(".")[0]
            out.append((number(dev.values[n.name]), n.name, n.kind, part, units.get((part, fam))))
    if "keys_gpio" in dev.parts:
        out += [(number(p), k, "wake", "keys_gpio", None) for p, k in dev.keys]
    for name, f, _ in dev.serial:
        unit = number(f.get("unit", "0"))
        for k, kind in (("pwr", "out"), ("irq", "in"), ("tx", "uart.tx"), ("rx", "uart.rx")):
            if k in f and f[k] != "NO_PIN":
                out.append((number(f[k]), f"{name}'s {k}", kind, "parts_serial", unit))
    return out


def panel_size(dev):
    """The display's width and height as it is held, or (None, None)."""
    w, h = (number(dev.values.get(k, "")) for k in ("LCD_PANEL_W", "LCD_PANEL_H"))
    turned = any(x in dev.values.get("LCD_ROT", "") for x in ("90", "270"))
    return (h, w) if turned else (w, h)


def check(dev):
    """(errors, warnings)"""
    bad, warn = [], []
    chip = dev.chip
    given, before = {}, []
    for p in dev.parts:
        if p in before:
            bad.append(f"{p} is in PDA_PARTS twice")
            continue
        part = chip.parts.get(p)
        if not part:
            near = [x for x in chip.parts if p.split("_")[0] in x]
            bad.append(f"no part called '{p}'" + (f": is it {' or '.join(near)}?" if near else
                                                 " (tools/device.py parts)"))
            continue
        for g in part.gives:
            if g in given:
                bad.append(f"{p} and {given[g]} both bring '{g}': keep one")
            given[g] = p
        for w in part.with_:
            if w not in before:
                bad.append(f"{p} works through {w}: put {w} before it in PDA_PARTS")
        need = (dev.sets.get("PDA_PART_NEEDS_" + p) or [None])[0]
        if need and need not in before:
            bad.append(f"PDA_PART_NEEDS_{p}: {need} must come before it in PDA_PARTS")
        before.append(p)

    missing = {}
    for part, n in dev.needs:
        there = n.name in dev.defined
        if n.instead and any(alt in dev.defined for alt in n.instead.split("|")):
            continue
        if not there and not n.optional:
            missing.setdefault(n.name, (n, []))[1].append(part or "the chip's port")
    for name, (n, who) in missing.items():
        alt = f" (or #define {' or '.join(n.instead.split('|'))})" if n.instead else ""
        about = f": {n.about}" if n.about else ""
        bad.append(f"pins.h has no {name}{alt}, which {' and '.join(who)} needs{about}")

    info, board = chip.info, chip.board(dev.board)
    if info and dev.board and not board:
        warn.append(f"firmware/port/{chip.name}/pins.json doesn't know the board '{dev.board}', so "
                    "pins that its own parts use can't be checked")
    if board.get("psram_mb") and dev.psram not in board["psram_mb"]:
        warn.append(f"PDA_DEVICE_PSRAM_MB is {dev.psram}, but a {board['about']} has "
                    f"{' or '.join(map(str, board['psram_mb']))} MB: the OS would have too little")
    elif dev.psram not in (8, 16):
        bad.append("PDA_DEVICE_PSRAM_MB must be 8 or 16")

    # Lines two parts may share because their drivers take turns (each says how in its header).
    shared_ok = {frozenset(("PIN_IR_TX", "PIN_IRDA_TX"))}  # ir_pio.c, irda_pio.c: TXD and the remote's LED
    on, waking = {}, set()
    for pin, what, kind, part, unit in use_pins(dev):
        if pin is None:
            warn.append(f"{what} is not a plain number, so it wasn't checked")
            continue
        if pin in on and frozenset((on[pin], what)) in shared_ok:
            continue
        if pin in on:
            bad.append(f"pin {pin} is used twice: {on[pin]} and {what}")
        on[pin] = what
        if pin >= XPIN_BASE:  # on the I2C expander (hal/port.h PORT_XPIN)
            if "XPIN_I2C_ADDR" not in dev.defined:
                bad.append(f"{what} is on the expander (PORT_XPIN), but pins.h has no XPIN_I2C_ADDR")
            elif not 0 <= pin - XPIN_BASE <= 7:
                bad.append(f"{what} is on expander pin {pin - XPIN_BASE}; it has pins 0 to 7")
            elif kind not in ("out", "in"):
                bad.append(f"{what} is on the expander, which can't be {kind} (only out or in)")
            continue
        if kind == "wake":
            waking.add(pin)
        if not info:
            continue
        if not 0 <= pin < info["pins"]:
            bad.append(f"{what} is on pin {pin}, but the {info['name']} has pins 0 to {info['pins'] - 1}")
            continue
        taken = board.get("reserved", {}).get(str(pin)) or info.get("reserved", {}).get(str(pin))
        if taken:
            bad.append(f"{what} is on pin {pin}, which is taken: {taken}")
            continue
        fam, _, sig = kind.partition(".")
        fn = f"{fam}{unit}.{sig}" if sig and unit is not None else kind
        can = chip.pins_for(fn)
        if can is not None and pin not in can:
            free = [str(p) for p in can if str(p) not in board.get("reserved", {})]
            bad.append(f"{what} is on pin {pin}, which can't be {fn}. These can: {', '.join(free)}")
    if not info:
        warn.append(f"there is no firmware/port/{chip.name}/pins.json, so what each pin can do wasn't checked")

    buses = {}  # two parts that each open the same block
    for part, n in dev.needs:
        if n.kind in ("spi", "uart") and n.name in dev.values:
            buses.setdefault((n.kind, number(dev.values[n.name])), []).append(part)
    for name, f, _ in dev.serial:
        buses.setdefault(("uart", number(f.get("unit", "0"))), []).append(name)
    sout = (info or {}).get("sout")  # on some chips the display's bus is one of these blocks
    if sout and any(n.kind == "sout.clk" and n.name in dev.values for _, n in dev.needs):
        buses.setdefault((sout[:-1], int(sout[-1])), []).append("the display's bus")
    for (kind, unit), who in buses.items():
        if len(who) > 1:
            bad.append(f"{' and '.join(who)} both use {kind}{unit}: each needs its own")

    addr = {}
    if "XPIN_I2C_ADDR" in dev.values:
        addr[number(dev.values["XPIN_I2C_ADDR"])] = "XPIN_I2C_ADDR"
    for part, n in dev.needs:
        if n.kind == "i2c" and n.name in dev.values:
            a = number(dev.values[n.name])
            if a is not None and a in addr and addr[a] != n.name:
                bad.append(f"two I2C addresses are the same, 0x{a:02X}: {addr[a]} and {n.name}")
            addr[a] = n.name
    tca = {}
    for part, n in dev.needs:
        if n.kind == "tca" and n.name in dev.values:
            t = number(dev.values[n.name])
            if t is None or not 0 <= t <= 17:
                bad.append(f"{n.name}: a TCA8418 has pins 0 to 17 (ROW0-7, then COL0-9)")
                continue
            if t in tca:
                bad.append(f"the TCA8418's pin {t} is used twice: {tca[t]} and {n.name}")
            tca[t] = n.name
            rows, cols = (number(dev.values.get(k, "0")) or 0 for k in ("KEYPAD_ROWS", "KEYPAD_COLS"))
            if (rows >> t & 1) if t < 8 else (cols >> (t - 8) & 1):
                bad.append(f"{n.name} is on the TCA8418's pin {t}, which the button matrix uses")

    if "parts_serial" in dev.parts and not (dev.dir / "device.c").exists():
        bad.append("parts_serial needs a device.c with the list of built-in parts "
                   "(firmware/devices/template/device.c)")
    if "keys_gpio" in dev.parts and len(dev.keys) > 8:
        bad.append("keys_gpio takes eight buttons at most")

    lines = (info or {}).get("wake_lines", 99)
    if "PIN_KEYS_WAKE" in dev.defined:
        waking -= {number(p) for p, _ in dev.keys}
    if len(waking) > lines:
        warn.append(f"{len(waking)} pins should wake the device, and the {info['name']} watches {lines}: "
                    "some won't. Join the buttons with diodes into PIN_KEYS_WAKE")
    pins = (info or {}).get("wake_pins")
    for p in sorted(waking):
        if pins is not None and p not in pins:
            warn.append(f"{on[p]} is on pin {p}, which can't wake the {info['name']}")
    w, h = panel_size(dev)
    if w and h:
        top = [number(x) for x in dev.sets.get("PDA_DEVICE_LCD_MAX", ["240", "400"])]
        if w > top[0] or h > top[1]:
            bad.append(f"the display is {w} x {h} as it is held, but the build has room for {top[0]} x "
                       f"{top[1]}: set(PDA_DEVICE_LCD_MAX {w} {h}) in device.cmake")
        if w < 240 or h < 240:
            warn.append(f"the display is {w} x {h}: the built-in apps are made for 240 x 240 and more")
    if "display" not in given:
        warn.append("there is no display: the OS runs, and you talk to it over its console")
    if "touch" not in given and not any(p.startswith("keys_") for p in dev.parts):
        warn.append("there is no touch and no button, so nobody can use it")
    if "clock" not in given:
        warn.append("there is no clock chip: the time is lost whenever the device is off")
    if "card" not in given:
        warn.append("there is no card: the user's data and apps need one")
    return bad, warn


# ---- The commands ------------------------------------------------------------------------------

def cmd_check(args):
    names = args.device or sorted(d.name for d in DEVICES.iterdir() if (d / "device.cmake").exists())
    failed = False
    for name in names:
        dev = Device(name)
        bad, warn = check(dev)
        for text in bad:
            print(f"{dev.name}: ERROR: {text}")
        if args.device:
            for text in warn:
                print(f"{dev.name}: note: {text}")
        print(f"{dev.name}: " + (f"{len(bad)} to put right" if bad else "good"))
        failed |= bool(bad)
    if args.self_test:
        failed |= self_test()
    return 1 if failed else 0


def self_test():
    """Do the parts' lists say what their code uses? (ctest tools.device)"""
    bad = False
    for chip in [Chip(c) for c in chips()]:
        every = {n.name for p in chip.parts.values() for n in p.needs} | {n.name for n in chip.needs}
        every |= {alt for p in chip.parts.values() for n in p.needs if n.instead for alt in n.instead.split("|")}
        files = [(p.file, p.needs) for p in chip.parts.values()]
        for f, needs in files:
            text = re.sub(r"/\*.*?\*/|//[^\n]*", "", f.read_text(), flags=re.S)
            own = set(re.findall(r"#define\s+(\w+)", text))
            used = set(re.findall(r"\b(?:PIN|TCA|I2C_ADDR|KEYPAD|KEYS|LCD)_[A-Z0-9_]+\b", text)) - own
            listed = {n.name for n in needs}
            for name in sorted(used & every - listed):
                print(f"{f.name}: uses {name}, which its list (pins.h:) doesn't have")
                bad = True
            for name in sorted(used - every):
                if re.match(r"PIN_|I2C_ADDR_", name):
                    print(f"{f.name}: uses {name}, which no part's list has")
                    bad = True
            for n in needs:
                if n.name not in text and n.name != "PIN_SENSE_EN":
                    print(f"{f.name}: its list has {n.name}, which it doesn't use")
                    bad = True
    print("the parts' lists: " + ("not right" if bad else "good"))
    return bad


def cmd_show(args):
    dev = Device(args.device[0])
    info = dev.chip.info or {}
    board = dev.chip.board(dev.board)
    print(f"{dev.name}: {info.get('name', dev.chip.name)}"
          + (f", {board['about']}" if board.get("about") else "") + f", {dev.psram} MB of PSRAM\n")
    for p in dev.parts:
        part = dev.chip.parts.get(p)
        print(f"  {p:<16}{part.about if part else '?'}")
    print("\n  Pin  Used for")
    rows = {pin: f"{what} ({part or 'the port'})" for pin, what, _, part, _ in use_pins(dev) if pin is not None}
    rows.update({int(k): v for k, v in board.get("reserved", {}).items()})
    rows.update({int(k): v for k, v in info.get("reserved", {}).items()})
    for pin in range(info.get("pins", max(rows, default=0) + 1)):
        print(f"  {pin:>3}  {rows.get(pin, '-')}")
    return 0


def cmd_parts(args):
    chip = Chip(args.chip)
    for name in sorted(chip.parts, key=lambda n: (chip.parts[n].gives or ["~"], n)):
        p = chip.parts[name]
        print(f"{name}: {p.about}" + (f" [{', '.join(p.gives)}]" if p.gives else "")
              + (f", through {', '.join(p.with_)}" if p.with_ else ""))
        for n in p.needs:
            extra = f" [{n.default}]" if n.default else ""
            print(f"    {n.name + n.args:<20}{n.kind}{' (optional)' if n.optional else ''}{extra}"
                  + (f": {n.about}" if n.about else ""))
    return 0


def features_without(dev):
    given = {g for p in dev.parts if p in dev.chip.parts for g in dev.chip.parts[p].gives}
    have = {f for g in given for f in GROUP_FEATURES.get(g, [])}
    return [f for g in GROUP_FEATURES.values() for f in g if f not in have]


SERIAL_FAKES = {"location": "gps", "camera": "camera", "microphone": "audio", "speaker": "audio",
                "mesh": "mesh", "cellular": "cellular", "climate": "env", "thermal": "thermal",
                "fingerprint": "fingerprint", "keyboard": "keyboard"}


def cmd_run(args):
    dev = Device(args.device)
    sim = Path(os.environ.get("PDA_SIM") or ROOT / "build-sim" / "pda-sim")
    if not sim.exists():
        raise Bad(f"build the simulator first ({sim}): cmake -S sim -B build-sim -G Ninja && "
                  "cmake --build build-sim")
    line = [str(sim), "--psram", str(dev.psram), "--data-dir", str(ROOT / "sim-data" / dev.name)]
    w, h = panel_size(dev)
    if w and h:
        line += ["--panel", f"{w}x{h}@{number(dev.values.get('LCD_PITCH_UM', '')) or 200}"]
    without = features_without(dev)
    if without:
        line += ["--without", ",".join(without)]
    fakes = sorted({SERIAL_FAKES[f] for _, _, fs in dev.serial for f in fs if f in SERIAL_FAKES})
    if fakes:
        line += ["--builtin", ",".join(fakes)]
    line += args.more
    print(" ".join(line))
    sys.stdout.flush()
    if args.dry_run:
        return 0
    os.execv(line[0], line)


# ---- new ---------------------------------------------------------------------------------------

def ask(question, default, choices=None):
    if not sys.stdin.isatty():
        return default
    while True:
        a = input(f"{question} [{default}] ").strip() or default
        if not choices or a in choices:
            return a
        print("  one of: " + ", ".join(choices))


def yes(question, default=True):
    return ask(question + " (y/n)", "y" if default else "n").lower().startswith("y")


QUESTIONS = [("display", "Screen"), ("touch", "Touch"), ("clock", "Clock chip"),
             ("power", "Charger and battery"), ("card", "Memory card"), ("light", "Screen light"),
             ("buzzer", "Buzzer"), ("vibrate", "Vibration motor"), ("torch", "Flashlight"),
             ("wheel", "Brightness wheel"), ("wifi", "Wi-Fi and Bluetooth"), ("usb", "USB"),
             ("nfc", "NFC"), ("ir", "Infrared remote control"), ("irda", "Infrared beaming"),
             ("modules", "Module connector"), ("native", "Native apps (C and Rust)")]


def choose_parts(chip):
    out = []
    for group, title in QUESTIONS:
        have = [p for p in chip.parts.values() if group in p.gives]
        if not have:
            continue
        for p in have:
            print(f"  {p.name}: {p.about}")
        names = [p.name for p in have]
        usual = names[0] if group in ("display", "touch", "clock", "card", "usb", "native") else "none"
        a = ask(title + "?", usual, names + ["none"])
        if a != "none":
            out.append(a)
    return out


def order_parts(chip, names):
    """With what they work through, in an order that starts."""
    out = []

    def add(p):
        if p not in chip.parts:
            raise Bad(f"no part called '{p}' on {chip.name} (tools/device.py parts {chip.name})")
        for w in chip.parts[p].with_:
            add(w)
        if p not in out:
            out.append(p)
    first = ["lcd_", "clock_", "touch_", "keys_", "power_"]
    for p in sorted(names, key=lambda n: next((i for i, f in enumerate(first) if n.startswith(f)), 9)):
        add(p)
    return out


class Pins:
    """Hands out pins that can do the work, the least useful ones first."""

    def __init__(self, chip, board):
        info = chip.info
        self.chip = chip
        taken = set(map(int, {**info.get("reserved", {}), **board.get("reserved", {})}))
        self.avoid = set(info.get("avoid", []))
        self.free = [p for p in range(info["pins"]) if p not in taken]
        self.free.sort(key=lambda p: p in self.avoid)
        self.special = set(info["functions"].get("adc", []))

    def take(self, fn, near=None):
        can = self.chip.pins_for(fn)
        fits = [p for p in self.free if can is None or p in can]
        if fn == "wake" and self.chip.info.get("wake_pins"):
            fits = [p for p in fits if p in self.chip.info["wake_pins"]] or fits
        if not fits:
            raise Bad(f"no free pin left that can be {fn}")
        if near is not None:
            fits.sort(key=lambda p: (p in self.avoid, p < near, abs(p - near)))
        elif can is None:
            fits.sort(key=lambda p: (p in self.avoid, p in self.special))
        self.free.remove(fits[0])
        return fits[0]


def write_pins(chip, board, parts, keys):
    pins = Pins(chip, board)
    out, done, spi_used, tca_spare = {}, set(), set(), []
    tca_free = [p for p in range(17, 3, -1) if p not in (8, 9, 10, 11)]
    if chip.info.get("sout") and any(n.kind == "sout.clk" for p in parts for n in chip.parts[p].needs):
        spi_used.add(chip.info["sout"])
    groups = [(None, chip.needs)] + [(p, chip.parts[p].needs) for p in parts]
    # the buses first: they can use the fewest pins
    groups_by_need = sorted(groups, key=lambda g: not any("." in n.kind or n.kind == "adc" for n in g[1]))
    for part, needs in groups_by_need:
        lines, unit, last = [], {}, None
        for n in needs:
            if n.name in done:
                continue
            if n.optional and n.kind not in UNIT_KINDS:
                continue  # another part may need it: written there, or left out
            done.add(n.name)
            fam, _, sig = n.kind.partition(".")
            v = None
            if n.kind in UNIT_KINDS:
                blocks = sorted({f.partition(".")[0] for f in chip.info["functions"]
                                 if re.match(UNIT_KINDS[n.kind] + r"\d", f)}) or \
                    [f"{UNIT_KINDS[n.kind]}{i}" for i in chip.info.get("blocks", {}).get(UNIT_KINDS[n.kind], [0, 1])]
                want = f"{UNIT_KINDS[n.kind]}{n.default or 0}"
                free = [b for b in ([want] if want in blocks else []) + blocks if b not in spi_used]
                if not free:
                    raise Bad(f"{part}: the {chip.info['name']} has no {n.kind} block left")
                spi_used.add(free[0])
                v = unit[UNIT_KINDS[n.kind]] = int(re.sub(r"\D*", "", free[0][len(UNIT_KINDS[n.kind]):]))
            elif n.optional:
                continue
            elif n.kind in PIN_KINDS:
                fn = f"{fam}{unit[fam]}.{sig}" if fam in unit else n.kind
                v = last = pins.take(fn, last if "." in n.kind else None)
            elif n.kind == "tca":
                v = tca_free.pop(0)
                tca_spare.append(f"{{{n.name}, {'TCA_STATUS_PULLUP' if 'STAT' in n.name and 'QI' not in n.name else 'TCA_STATUS'}}}")
            elif n.kind == "keys":
                continue
            elif n.name == "EXP_POWER":
                p = pins.take("out")
                lines.append(("PIN_EXP_PWR_EN", str(p), "EXP_3V3's load switch, high = on"))
                v = "(port_pin(PIN_EXP_PWR_EN, (on) ? PORT_HIGH : PORT_LOW), true)"
            else:
                v = n.default
            lines.append((n.name + n.args, v if v is None else str(v), n.about))
        out[part] = lines
    if "keys_gpio" in parts:
        each = [(pins.take("wake"), k) for k in keys]
        out["keys_gpio"] = [("KEYS_GPIO(X)", " ".join(f"X({p}, {k})" for p, k in each),
                             "each button to ground")]
    for part, lines in out.items():
        for i, (name, v, about) in enumerate(lines):
            if name == "TCA_SPARE_PINS":
                lines[i] = (name, ", ".join(tca_spare) or "{17, TCA_IN}", about)
    text = []
    for part, _ in groups:
        if not out.get(part):
            continue
        title = f"{chip.parts[part].file.relative_to(FW)}: {chip.parts[part].about}" if part else \
            "The I2C bus and what else the chip's port needs"
        text.append(f"/* {title} */")
        width = max(len(n) for n, v, _ in out[part] if len(n) < 20) if out[part] else 0
        for name, v, about in out[part]:
            text.append(f"#define {name:<{width}} {v}" + (f" /* {about} */" if about else ""))
        text.append("")
    return "\n".join(text)


def display_of(parts):
    return next((p for p in parts if p.startswith("lcd_")), None)


def cmd_new(args):
    if not re.fullmatch(r"[a-z][a-z0-9_]*", Path(args.name).name):
        raise Bad("a device's name has small letters, digits and _, and starts with a letter")
    folder = Path(args.name) if "/" in args.name else DEVICES / args.name
    if folder.exists():
        raise Bad(f"{folder} is there already")
    chip = Chip(args.chip or ask("Chip?", "rp2350" if "rp2350" in chips() else chips()[0], chips()))
    if not chip.info:
        raise Bad(f"firmware/port/{chip.name}/pins.json is missing: it says what each pin can do")
    boards = chip.info.get("boards", {})
    board = args.board or (ask("Board?", next(iter(boards)), list(boards)) if boards else "")
    psram = args.psram or int((chip.board(board).get("psram_mb") or [8])[0])
    if args.parts is not None:
        names = [p for p in args.parts.split(",") if p]
    elif sys.stdin.isatty():
        names = choose_parts(chip)
    else:
        raise Bad("say which parts it has: --parts card_sd,keys_gpio,... (tools/device.py parts)")
    keys = ["KEY_" + k.strip().upper() for k in (args.keys or "power,up,down").split(",")]
    if not any(p.startswith("keys_") for p in names) and "keys_gpio" in chip.parts and \
            (args.keys or (args.parts is None and yes("Buttons on the chip's own pins?"))):
        if args.keys is None:
            keys = ["KEY_" + k.strip().upper() for k in
                    ask("  Which? (power, up, down, left, right, app1 to app4)", "power,up,down").split(",")]
        names.append("keys_gpio")
    parts = order_parts(chip, names)
    pins = write_pins(chip, chip.board(board), parts, keys)

    includes = ""
    if "keys_tca8418" in parts:
        includes = '#include "drivers/keys_tca8418.h"\n' + includes
    if display_of(parts) or "touch_ft6x36" in parts:  # true and false
        includes = "#include <stdbool.h>\n\n" + includes if includes else "#include <stdbool.h>\n"
    if "clock_rv3032" in parts and "LCD_EXTCOMIN" in pins:
        includes = includes.rstrip("\n") + ('\n' if '"' in includes else '\n\n') + '#include "drivers/clock_rv3032.h"\n'
        pins = re.sub(r"#define LCD_EXTCOMIN\(on\) .*?( /\*|$)", r"#define LCD_EXTCOMIN(on) clock_rv3032_clkout(on)\1",
                      pins, flags=re.M)
    folder.mkdir(parents=True)
    name = folder.name
    (folder / "device.cmake").write_text(
        f"# {name}: made by tools/device.py (docs/porting.md \"A new device\").\n"
        f"set(PDA_CHIP {chip.name})\n"
        + (f"set(PDA_CHIP_BOARD {board})\n" if board else "")
        + f"set(PDA_DEVICE_PSRAM_MB {psram})\n"
        + ("set(PDA_DEVICE_LCD_FITTED ON) # the display can't be asked whether it is there\n"
           if display_of(parts) else "")
        + "\n# The parts it has, in the order they are started.\nset(PDA_PARTS\n"
        + "".join(f"    {p:<16} # {chip.parts[p].about}\n" for p in parts) + ")\n")
    guard = f"PDA_DEVICE_PINS_H"
    (folder / "pins.h").write_text(
        f"/*\n * pins.h — how {name} is wired: the only place where its pin numbers are written.\n *\n"
        " * Made by tools/device.py, which chose free pins that can do each job. CHANGE THEM to how\n"
        f" * your device is really wired, then run `tools/device.py check {args.name}`.\n */\n"
        f"#ifndef {guard}\n#define {guard}\n\n{includes}{chr(10) if includes else ''}{pins}\n#endif\n")
    if "parts_serial" in parts:
        shutil.copy(DEVICES / "template" / "device.c", folder / "device.c")
    print(f"\nWrote {folder}/device.cmake and pins.h"
          + (" and device.c (an example GPS: make it yours)" if "parts_serial" in parts else "") + ".")
    dev = Device(args.name)
    bad, warn = check(dev)
    for t in bad:
        print("  ERROR: " + t)
    for t in warn:
        print("  note: " + t)
    which = args.name if "/" not in args.name else folder.resolve()
    if (chip.dir / "idf").is_dir():
        build = f"idf.py -C firmware/port/{chip.name}/idf -B build-{name} -DPDA_DEVICE={which} build"
    else:
        build = (f"cmake -S firmware -B build-{name} -G Ninja -DPDA_DEVICE={which} && "
                 f"cmake --build build-{name}")
    print(f"""
Next:
  1. Put your real pin numbers in {folder}/pins.h
  2. tools/device.py check {args.name}
  3. tools/device.py run {args.name}          (try it in the simulator)
  4. {build}""")
    return 1 if bad else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True, metavar="command")
    p = sub.add_parser("new", help="make a device's folder")
    p.add_argument("name")
    p.add_argument("--chip", help="a folder in firmware/port/")
    p.add_argument("--board", help="the chip's SDK board, if it has boards")
    p.add_argument("--psram", type=int, choices=(8, 16), help="MB")
    p.add_argument("--parts", help="with commas: card_sd,keys_gpio,...")
    p.add_argument("--keys", help="buttons on the chip's pins: power,up,down")
    p.set_defaults(fn=cmd_new)
    p = sub.add_parser("check", help="find mistakes in a device's folder")
    p.add_argument("device", nargs="*")
    p.add_argument("--self-test", action="store_true", help="also the parts' own lists")
    p.set_defaults(fn=cmd_check)
    p = sub.add_parser("show", help="its parts and pins")
    p.add_argument("device", nargs=1)
    p.set_defaults(fn=cmd_show)
    p = sub.add_parser("parts", help="every part there is")
    p.add_argument("chip", nargs="?", default="rp2350")
    p.set_defaults(fn=cmd_parts)
    p = sub.add_parser("run", help="run it in the simulator")
    p.add_argument("--dry-run", action="store_true", help="only print the simulator's command")
    p.add_argument("device")
    p.add_argument("more", nargs=argparse.REMAINDER)
    p.set_defaults(fn=cmd_run)
    args = ap.parse_args()
    try:
        return args.fn(args)
    except Bad as e:
        print(f"device.py: {e}", file=sys.stderr)
        return 2
    except (EOFError, KeyboardInterrupt):
        print()
        return 130


if __name__ == "__main__":
    sys.exit(main())
