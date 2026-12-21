#!/usr/bin/env python3
"""gen.py: the first drafts of the Rev 0 schematic sheets, block by block (hardware/rev0/README.md).

    python3 hardware/rev0/gen.py          # writes lib/, rev0.kicad_sch and sheets/*.kicad_sch
    kicad-cli sch erc hardware/rev0/rev0.kicad_sch

A sheet stays generated only until someone edits it in KiCad; after that, edit the sheet and remove its
function here (keep the root's sheet list in step). Pin numbers must match firmware/devices/rev0/pins.h
(CLAUDE.md §10 rule 6).
"""

import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
from kisch import Sheet, lib_symbol, stock, uid, KICAD_SYM  # noqa: E402

PROJECT = "rev0"
DATE = "2026-12-21"
ROOT_UUID = uid(PROJECT, "root")

FP_R0402 = "Resistor_SMD:R_0402_1005Metric"
FP_C0805 = "Capacitor_SMD:C_0805_2012Metric"
FP_TP = "TestPoint:TestPoint_Pad_D1.5mm"
FP_PICO = "Module:RaspberryPi_Pico_Common_SMD"

# ---------------------------------------------------------------------------------------------------
# The project's own symbols (lib/almanac.kicad_sym)

PICO_PLUS_PIN_TYPES = {
    "3V3": "power_in",      # fed by the carrier's 3.3 V (option A: the module's LDO is off)
    "VSYS": "passive",      # left unconnected on Rev 0
    "VBUS": "power_out",    # the module's USB-C
    "GND": "passive",
    "AGND": "passive",
    "ADC_VREF": "passive",  # filtered from 3V3 on the module
    "RUN": "input",
    "3V3_EN": "input",
}


def pico_plus_2_w():
    """The Pimoroni Pico Plus 2 W, from KiCad's RaspberryPi_Pico symbol (same 40 edge pins): pins named
    as Pimoroni's pinout does, and typed for how Rev 0 powers it."""
    t = lib_symbol(f"{KICAD_SYM}/MCU_Module.kicad_sym", "RaspberryPi_Pico")
    t = t.replace('(symbol "RaspberryPi_Pico', '(symbol "Pimoroni_Pico_Plus_2_W')
    t = re.sub(r'"GPIO(2[678])_ADC([012])"', lambda m: f'"GP{m.group(1)}_A{m.group(2)}"', t)
    t = re.sub(r'"GPIO(\d+)"', r'"GP\1"', t)
    first_gnd = [True]

    def retype(m):
        name = m.group(3)
        typ = PICO_PLUS_PIN_TYPES.get(name, m.group(1))
        if name == "GND" and first_gnd[0] and "(hide yes)" not in m.group(0):
            typ, first_gnd[0] = "power_in", False
        return m.group(0).replace(f"(pin {m.group(1)} ", f"(pin {typ} ", 1)

    t = re.sub(r'\(pin (\w+) (\w+)(?:(?!\(pin ).)*?\(name "([^"]*)"', retype, t, flags=re.S)

    def prop(name, value):
        nonlocal t
        t = re.sub(r'(\(property "%s" )"[^"]*"' % name, lambda m: m.group(1) + '"' + value + '"', t, count=1)

    prop("Value", "Pimoroni_Pico_Plus_2_W")
    prop("Footprint", FP_PICO)
    prop("Datasheet", "https://cdn.shopify.com/s/files/1/0174/1800/files/Pimoroni_Pico_Plus_2_W_Schematic.pdf")
    prop("Description", "Pimoroni Pico Plus 2 W: RP2350B, 16 MB flash, 8 MB PSRAM, RM2 radio; Pico pinout, "
         "castellated, 51 x 21 mm. Only GP0-22 and GP26-28 reach the edge (GP26-28 joined to GP40-42 "
         "through 1 kOhm); no inner pads")
    prop("ki_keywords", "RP2350B Pimoroni Pico Plus 2 W PSRAM RM2 wifi bluetooth module")
    return t


def write_lib():
    os.makedirs(os.path.join(HERE, "lib"), exist_ok=True)
    with open(os.path.join(HERE, "lib", "almanac.kicad_sym"), "w") as f:
        f.write('(kicad_symbol_lib\n  (version 20241209)\n  (generator "almanac_gen")\n'
                '  (generator_version "10.0")\n')
        f.write(pico_plus_2_w())
        f.write("\n)\n")
    with open(os.path.join(HERE, "sym-lib-table"), "w") as f:
        f.write('(sym_lib_table\n  (version 7)\n  (lib (name "almanac") (type "KiCad") '
                '(uri "${KIPRJMOD}/lib/almanac.kicad_sym") (options "") (descr "Almanac\'s own symbols"))\n)\n')


# ---------------------------------------------------------------------------------------------------
# Block 1: the module and the carrier's skeleton

def block1(path, page):
    s = Sheet("01_module", PROJECT, path, title="Rev 0: the module and the skeleton", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 1 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    U = "almanac:Pimoroni_Pico_Plus_2_W"
    s.use(U, pico_plus_2_w())
    s.use("power:GND", stock("power", "GND"))
    s.use("power:+3V3", stock("power", "+3V3"))
    s.use("power:PWR_FLAG", stock("power", "PWR_FLAG"))
    s.use("Device:R", stock("Device", "R"))
    s.use("Device:C", stock("Device", "C"))
    s.use("Connector:TestPoint", stock("Connector", "TestPoint"))

    def tp(ref, value, at, up=True):
        s.symbol("Connector:TestPoint", ref, value, at, rot=0 if up else 180, footprint=FP_TP, in_bom=False,
                 ref_at=(at[0] + 2.54, at[1] + (-2.54 if up else 3.81)),
                 val_at=(at[0] + 1.27, at[1] + (-2.54 if up else 5.08)), hide_val=True)

    def res(ref, value, at, lcsc, note=None):
        props = {"LCSC": lcsc}
        if note:
            props["Note"] = note
        s.symbol("Device:R", ref, value, at, footprint=FP_R0402, props=props)

    # The module.
    um = (152.4, 127)
    s.symbol(U, "U1", "Pimoroni Pico Plus 2 W", um, footprint=FP_PICO,
             props={"MPN": "Pimoroni Pico Plus 2 W", "Note": "hand-soldered on Rev 0; antenna end over a "
                    "copper keep-out (all layers) at the board edge"},
             ref_at=(um[0] - 19.05, um[1] - 39.37), val_at=(um[0] + 7.62, um[1] - 39.37))
    p = lambda n: s.pin_at(U, um, n)  # noqa: E731

    # 3V3 (pin 36): the carrier's 3.3 V (option A), with bulk capacitors at the pin for the radio.
    a = p("36")
    s.wire(a, (a[0], a[1] - 5.08))
    s.power("power:+3V3", (a[0], a[1] - 5.08))
    for ref, x in (("C1", 195.58), ("C2", 205.74)):
        c = (x, 90.17)
        s.symbol("Device:C", ref, "22uF", c, footprint=FP_C0805,
                 props={"LCSC": "C45783", "Note": "6.3 V or more, X5R; at U1 pin 36"})
        s.power("power:+3V3", s.pin_at("Device:C", c, "1"))
        s.power("power:GND", s.pin_at("Device:C", c, "2"))
    # VSYS (pin 39): not connected (USB would push back into the charger through the module's diode).
    s.no_connect(p("39"))
    # VBUS (pin 40): the module's USB-C, to the charger's input (block 2).
    a = p("40")
    s.wire(a, (a[0], 76.2), (139.7, 76.2))
    s.glabel("VBUS_USB", (139.7, 76.2), rot=180, shape="output")
    # 3V3_EN (pin 37): held low, the module's LDO off. A 0 ohm link, so option B can be tried by removing it.
    a = p("37")
    r1 = (a[0] - 7.62, a[1] + 3.81)
    s.wire(a, (r1[0], a[1]))
    res("R1", "0", r1, "C17168", note="option A: 3V3_EN low (remove for option B)")
    s.power("power:GND", s.pin_at("Device:R", r1, "2"))
    # RUN (pin 30): a test point to reset the module (it has its own pull-up).
    a = p("30")
    s.wire(a, (a[0] - 17.78, a[1]))
    s.label("RUN", (a[0] - 15.24, a[1]))
    tp("TP4", "RUN", (a[0] - 17.78, a[1]))
    # I2C0 on GP4 / GP5 (pins 6, 7): the main bus (touch, keypad, RTC, expander), also the Qw/ST connector.
    for num, net in (("6", "I2C_SDA"), ("7", "I2C_SCL")):
        a = p(num)
        s.wire(a, (a[0] - 12.7, a[1]))
        s.glabel(net, (a[0] - 12.7, a[1]), rot=180)
    for ref, net, x, tpref in (("R2", "I2C_SDA", 63.5, "TP5"), ("R3", "I2C_SCL", 73.66, "TP6")):
        r = (x, 110.49)
        res(ref, "4.7k", r, "C25900", note="the module has no I2C pull-ups (Pimoroni schematic, Qw/ST)")
        s.power("power:+3V3", s.pin_at("Device:R", r, "1"))
        b = s.pin_at("Device:R", r, "2")
        s.wire(b, (b[0], b[1] + 5.08))
        s.glabel(net, (b[0], b[1] + 5.08), rot=270)
        t = (x + 30.48, 116.84)
        s.glabel(net, t, rot=270)
        tp(tpref, net, t)
    # Ground: the module's GND pins and AGND; ADC_VREF is filtered on the module.
    s.power("power:GND", p("3"))
    a = p("33")
    s.wire(a, (a[0] + 5.08, a[1]))
    s.power("power:GND", (a[0] + 5.08, a[1]))
    s.no_connect(p("35"))

    # Power flags (until block 2 drives these nets) and the rail test points.
    for net, y, flag_rot in (("+3V3", 86.36, 0), ("GND", 106.68, 180)):
        s.power("power:" + net, (226.06, y))
        s.wire((226.06, y), (233.68, y))
        s.power("power:PWR_FLAG", (233.68, y), rot=flag_rot)
    s.power("power:+3V3", (251.46, 86.36))
    tp("TP2", "+3V3", (251.46, 86.36), up=False)
    s.glabel("VBUS_USB", (266.7, 86.36), rot=0, shape="input")
    tp("TP3", "VBUS_USB", (266.7, 86.36), up=False)
    s.power("power:GND", (251.46, 106.68))
    tp("TP1", "GND", (251.46, 106.68))

    s.text("Module power (option A, chosen 2026-12-21): the carrier's 3.3 V (TPS63802, block 2) feeds pin 36;\n"
           "3V3_EN is held low so the module's AP7366 LDO is off (saves about 60 uA); VSYS is left open.\n"
           "Leak to measure at bring-up: back through the off LDO into the module's VSYS, then its 100k\n"
           "3V3_EN pull-up (R5, into our low 3V3_EN) and its 150k/75k VSYS sense divider (R17/R16):\n"
           "roughly 25 + 12 uA (estimate). If it matters, remove R5 and R17 on the module.",
           (30.48, 172.72))
    s.text("Pins: only those of blocks 1 (power, RUN, I2C) are wired here. Each later block wires its own\n"
           "pins and changes firmware/devices/rev0/pins.h in the same commit (the plan: hardware/rev0/README.md).\n"
           "Reserved on the module: GP23/24/25/29 (radio), GP43 (VSYS sense), GP45 (BOOT), GP47 (PSRAM CS).\n"
           "USB data stays on the module's own USB-C. SWD is on its 3-pin JST connector.",
           (30.48, 195.58))
    s.text("Test points (docs/bringup.md): TP1 GND, TP2 +3V3, TP3 VBUS_USB, TP4 RUN, TP5 SDA, TP6 SCL.\n"
           "Later blocks add VBAT, VSYS (charger output) and +5V_LCD.", (30.48, 215.9))
    return s


# ---------------------------------------------------------------------------------------------------

BLOCKS = [
    ("01 Module and skeleton", "sheets/01_module.kicad_sch", block1),
]


def main():
    write_lib()
    os.makedirs(os.path.join(HERE, "sheets"), exist_ok=True)
    root = Sheet("root", PROJECT, "/" + ROOT_UUID, title="Almanac Rev 0 carrier board", page=1)
    root.uuid = ROOT_UUID
    root.date, root.rev = DATE, "0.1"
    root.comments = ["Pimoroni Pico Plus 2 W on a carrier (CLAUDE.md §10)", "Draft: not reviewed, not ordered"]
    for i, (name, file, fn) in enumerate(BLOCKS):
        su = root.sheet(name, file, (30.48 + 50.8 * (i % 6), 38.1 + 30.48 * (i // 6)), (40.64, 20.32), str(i + 2))
        fn("/" + ROOT_UUID + "/" + su, i + 2).write(os.path.join(HERE, file))
    root.text("Almanac Rev 0: the test board. One sheet per block, in the order of hardware/rev0/README.md:\n"
              "1 module and skeleton, 2 power, 3 display, 4 RTC, 5 touch, 6 buttons and the expander,\n"
              "7 microSD, 8 NFC, 9 infrared, 10 sound and feel, 11 expansion, 12 Qi.\n"
              "Pin map: firmware/devices/rev0/pins.h (kept in step with these sheets).", (30.48, 120.65))
    root.write(os.path.join(HERE, "rev0.kicad_sch"), root=True)
    pro = os.path.join(HERE, "rev0.kicad_pro")
    if not os.path.exists(pro):
        with open(pro, "w") as f:
            f.write('{\n  "meta": { "filename": "rev0.kicad_pro", "version": 3 },\n'
                    '  "sheets": [],\n  "text_variables": {}\n}\n')


if __name__ == "__main__":
    main()
