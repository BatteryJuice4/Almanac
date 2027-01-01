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
from kisch import Sheet, lib_symbol, make_ic, stock, uid, KICAD_SYM  # noqa: E402
import kisch  # noqa: E402

# --- Sourcing (2026-12-21): LCSC numbers looked up on JLCPCB's parts search, with stock. B = JLCPCB basic,
# P = preferred extended (no setup fee either way); the rest are extended (a setup fee per part kind per order).
def _src(lcsc, mpn=None, note=None, hand=False):
    d = {"LCSC": lcsc}
    if hand:  # fitted by hand, not by JLCPCB: saves an extended part's setup fee (hardware/tools/jlc_bom.py)
        d["Fit"] = "hand"
    if mpn:
        d["MPN"] = mpn
    if note:
        d["Sourcing"] = note
    return d

_SOURCING = {
    # resistors (UNI-ROYAL 0402WGF / 0805W8F)
    "R5": _src("C25755"), "R6": _src("C25762"), "R25": _src("C25092"), ("R23", "R66"): _src("C26083"),  # P P B B
    ("R27", "R32", "R33", "R34", "R35", "R36"): _src("C25792"),  # B
    "R24": _src("C25790"), "R8": _src("C25767"), "R65": _src("C25764"), "R7": _src("C11702"),  # P P B B
    "R9": _src("C25798"),  # P
    "R44": _src("C17480"),  # P, 0805
    # capacitors
    "C3": _src("C15849"), "C7": _src("C59461"), "C18": _src("C28323"), "C19": _src("C16772"),  # B B B B
    "C29": _src("C1523"), ("C52", "C54"): _src("C1567"), ("C44", "C45"): _src("C1548"),  # B B B
    "C6": _src("C19702"), "C4": _src("C15850"), "C5": _src("C19666"),
    ("C48", "C49"): _src("C14441"),  # P
    ("C50", "C51"): _src("C12220"), ("C46", "C47"): _src("C501825"), "C37": _src("C1532"),
    # inductors, thermistor, crystal
    "L1": _src("C668312", "DFE201612E-R47M=P2"), "L2": _src("C337891", "DFE201610E-2R2M=P2"),
    "L3": _src("C83438", "SWPA3015S220MT", "Sunlord, 22 uH 0.52 A, 3 x 3 mm: Taiyo Yuden's NR3015T220M is "
               "obsolete; check its pads against the NR-30xx footprint at placement"),
    ("L4", "L5"): _src("C113132", "LQW18ANR47G00D"),
    "RT1": _src("C77131", note="Murata marks it not for new designs: fine for Rev 0"),
    "Y1": _src("C3008209", "NX2016SA-27.12MHZ-EXS00A-CS06346", "CL 10 pF: C44/C45 15 pF"),
    # chips
    "U2": _src("C19725033"), "U3": _src("C2845237"), "U4": _src("C206177"), "U5": _src("C2842395"),
    "U6": _src("C165143"), "U8": _src("C38398"), "U9": _src("C138713"), "U11": _src("C5267436"),
    ("U10", "U12", "U13", "U16"): _src("C2681320"), ("U17", "U18"): _src("C6059", "74LVC125APW,118"),
    "U7": _src("C5366550", "RV-3032-C7-32.768KHZ-2.5PPM-TA-QA", "the grade LCSC stocks: fine for Rev 0"),
    "U14": _src("C141632", hand=True),  # through-hole
    "U15": _src("C222419", "TFDU4101-TR3", note="TR3: taped for side-view mounting (data sheet 81288 rev 2.5); Vishay marks it not for new designs: fine for Rev 0"),
    # semiconductors
    ("Q7", "Q8"): _src("C8545"), "D29": _src("C19077500"), ("D3", "D26", "D27", "D28"): _src("C20615805", "H5VLD3B", "preferred: 5 V two-way, 50 nA; was PESD5V0S1BA"),
    "D21": _src("C73929", "IR26-21C/L110/TR8", "Everlight 940 nm, 65 mA DC: R44's ~130 mA pulses at the carrier's "
                "~1/3 duty average about 45 mA in a burst"),
    ("D24", "D25"): _src("C85364", "SRV05-4-P-T7", "check its pinout matches ProTek's SRV05-4 before ordering"),
    # sound, switches, connectors
    # fitted by hand: big pads or through-hole, easy with an iron, so they don't pay an extended setup fee
    "BZ1": _src("C22359707", "CMT-8504-100-SMT-TR", hand=True),
    tuple(f"SW{i}" for i in range(1, 17) if i not in (1, 4, 8)): _src("C116501", "PTS810SJM250SMTRLFS", hand=True),
    ("SW1", "SW4", "SW8"): _src("C963349", "B3U-3000P", hand=True),  # the side keys, pressed from the edge
    ("J1", "J10"): _src("C295747", "S2B-PH-SM4-TB(LF)(SN)", hand=True),
    ("J4", "J7", "J8"): _src("C160402", "SM02B-SRSS-TB(LF)(SN)", hand=True),
    "J11": _src("C160403", "SM03B-SRSS-TB(LF)(SN)", hand=True),
    "J2": _src("C42431798", hand=True),  # back side
    "J9": _src("", "Almanac slot board (hardware/slot)", note="our own small board: the socket (LCSC C4808067) on it",
               hand=True),  # back side
    "J5": _src("C563728"), "J6": _src("C114218"),
    # not at LCSC
    "J3": _src("", note="not at LCSC: buy from DigiKey/Mouser and fit by hand (or JLCPCB global sourcing)", hand=True),
    "C22": _src("", note="not at LCSC: buy from DigiKey/Mouser and fit by hand", hand=True),
    "U1": _src("", note="from Pimoroni: soldered by hand", hand=True),
    "RV1": _src("", note="off the board: the thumbwheel the case takes"),
}
for _k, _v in _SOURCING.items():
    for _r in (_k if isinstance(_k, tuple) else (_k,)):
        kisch.PARTS[_r] = _v

PROJECT = "rev0"
DATE = "2026-12-21"
ROOT_UUID = uid(PROJECT, "root")

FP_R0402 = "Resistor_SMD:R_0402_1005Metric"
FP_C0805 = "Capacitor_SMD:C_0805_2012Metric"
FP_TP = "TestPoint:TestPoint_Pad_D1.5mm"
FP_PICO = "Module:RaspberryPi_Pico_Common_SMD"
FP_C0402 = "Capacitor_SMD:C_0402_1005Metric"
FP_C0603 = "Capacitor_SMD:C_0603_1608Metric"
FP_SOT23 = "Package_TO_SOT_SMD:SOT-23"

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


def bq25185():
    """TI BQ25185DLH (SLUSF65B Table 4-1; pin 11 is the thermal pad, to GND)."""
    return make_ic(
        "BQ25185", "U", "Package_DFN_QFN:Texas_DLH0010A_WSON-10-1EP_2.2x2mm_P0.4mm_EP0.9x1.5mm",
        "https://www.ti.com/lit/ds/symlink/bq25185.pdf",
        "1-cell 1 A standalone linear charger with power path (SYS 4.5 V), 3-18 V input, 25 V tolerant",
        left=[("10", "IN", "power_in"), None, ("7", "ILIM/VSET", "passive"), ("8", "ISET", "passive"),
              ("6", "TS/MR", "passive")],
        right=[("1", "SYS", "power_out"), ("2", "BAT", "passive"), None, ("9", "STAT1", "open_collector"),
               ("3", "STAT2", "open_collector"), None, ("4", "~{CE}", "input")],
        bottom=[("5", "GND", "power_in"), None, ("11", "EP", "passive")],
        keywords="charger lithium power path")


def tps63802():
    """TI TPS63802DLA (SLVSEU9D Table 7-1). VSON-HR 10, 2 x 3 mm: our footprint from the data sheet's land
    pattern (footprints.py)."""
    return make_ic(
        "TPS63802", "U", "almanac:Texas_DLA0010A_VSON-HR-10_2x3mm_P0.5mm", "https://www.ti.com/lit/ds/symlink/tps63802.pdf",
        "2 A buck-boost converter, 1.3-5.5 V in, adjustable out (FB 0.5 V), 11 uA quiescent",
        left=[("10", "VIN", "power_in"), None, ("1", "EN", "input"), ("2", "MODE", "input")],
        right=[("6", "VOUT", "power_out"), None, ("4", "FB", "input"), ("5", "PG", "open_collector")],
        top=[("9", "L1", "passive"), None, ("7", "L2", "passive")],
        bottom=[("3", "AGND", "power_in"), None, ("8", "GND", "power_in")], width=25.4,
        keywords="buck-boost regulator")


def tps61099():
    """TI TPS61099DRV, the adjustable version (SLVSD88M Table 5-1; pin 7 is the thermal pad, to GND)."""
    return make_ic(
        "TPS61099", "U", "Package_SON:WSON-6-1EP_2x2mm_P0.65mm_EP1x1.6mm",
        "https://www.ti.com/lit/ds/symlink/tps61099.pdf",
        "Synchronous boost converter, 0.7-5.5 V in, adjustable out (FB 1.0 V), 1 uA quiescent, true disconnect",
        left=[("6", "VIN", "power_in"), None, ("4", "EN", "input")],
        right=[("2", "VOUT", "power_out"), None, ("3", "FB", "input")],
        top=[("5", "SW", "passive")],
        bottom=[("1", "GND", "power_in"), ("7", "EP", "passive")], width=15.24,
        keywords="boost regulator memory LCD")


def tps61160():
    """TI TPS61160DRV (SLVS791E pin functions; pin 7 is the thermal pad, to GND)."""
    return make_ic(
        "TPS61160", "U", "Package_SON:WSON-6-1EP_2x2mm_P0.65mm_EP1x1.6mm",
        "https://www.ti.com/lit/ds/symlink/tps61160.pdf",
        "White LED driver (boost, 38 V open-LED protection), 2.7-18 V in, FB 200 mV, PWM dimming on CTRL",
        left=[("6", "VIN", "power_in"), None, ("5", "CTRL", "input"), None, ("2", "COMP", "passive")],
        right=[("4", "SW", "passive"), None, ("1", "FB", "input")],
        bottom=[("3", "GND", "power_in"), ("7", "EP", "passive")], width=15.24,
        keywords="LED driver backlight boost")


def rv3032():
    """Micro Crystal RV-3032-C7 (application manual rev 1.3, 2.1-2.2). C7 package, 3.2 x 1.5 mm, 8 pads: our
    footprint from the manual's land pattern (footprints.py)."""
    return make_ic(
        "RV-3032-C7", "U", "almanac:RV-3032-C7", "https://www.microcrystal.com/en/products/real-time-clock-rtc-modules/rv-3032-c7",
        "Temperature-compensated real-time clock, I2C 0x51, +/-1.5 ppm (0-50 C), 160 nA, backup switchover, "
        "trickle charger, CLKOUT",
        left=[("6", "VDD", "power_in"), ("1", "VBACKUP", "passive"), None, ("4", "EVI", "input")],
        right=[("2", "SDA", "bidirectional"), ("8", "SCL", "input"), None, ("3", "~{INT}", "open_collector"),
               ("7", "CLKOUT", "output")],
        bottom=[("5", "VSS", "power_in")], width=20.32,
        keywords="RTC real time clock TCXO")


def tca8418():
    """TI TCA8418RTW (SCPS215G pin functions; pin 25 is the thermal pad, to GND)."""
    return make_ic(
        "TCA8418", "U", "Package_DFN_QFN:Texas_RTW_WQFN-24-1EP_4x4mm_P0.5mm_EP2.7x2.7mm",
        "https://www.ti.com/lit/ds/symlink/tca8418.pdf",
        "I2C keypad scanner, 8 x 10 matrix or 18 GPIO, event FIFO, I2C 0x34",
        left=[("8", "ROW0", "bidirectional"), ("7", "ROW1", "bidirectional"), ("6", "ROW2", "bidirectional"),
              ("5", "ROW3", "bidirectional"), ("4", "ROW4", "bidirectional"), ("3", "ROW5", "bidirectional"),
              ("2", "ROW6", "bidirectional"), ("1", "ROW7", "bidirectional"), None,
              ("22", "SDA", "bidirectional"), ("23", "SCL", "input"), None,
              ("24", "~{INT}", "open_collector"), None, ("20", "~{RESET}", "input")],
        right=[("9", "COL0", "bidirectional"), ("10", "COL1", "bidirectional"), ("11", "COL2", "bidirectional"),
               ("12", "COL3", "bidirectional"), ("13", "COL4", "bidirectional"), ("14", "COL5", "bidirectional"),
               ("15", "COL6", "bidirectional"), ("16", "COL7", "bidirectional"), ("17", "COL8", "bidirectional"),
               ("18", "COL9", "bidirectional")],
        top=[("21", "VCC", "power_in")],
        bottom=[("19", "GND", "power_in"), ("25", "EP", "passive")], width=20.32,
        keywords="keypad scanner GPIO expander I2C")


def st25r3916b():
    """ST ST25R3916B, VFQFPN32 (DS13541 Rev 8, Table 2; pin 33 is the thermal pad, to GND)."""
    P, O, I = "power_in", "output", "input"
    return make_ic(
        "ST25R3916B", "U", "Package_DFN_QFN:QFN-32-1EP_5x5mm_P0.5mm_EP3.6x3.6mm",
        "https://www.st.com/resource/en/datasheet/st25r3916b.pdf",
        "NFC reader/writer, card emulation, 1.4 W output, low-power card detection, SPI or I2C",
        left=[("8", "VDD", P), ("10", "VDD_TX", P), ("1", "VDD_IO", P), None, ("29", "~{BSS}", I),
              ("30", "SCLK", I), ("31", "MOSI", I), ("32", "MISO", "tri_state"), ("27", "IRQ", O),
              ("28", "MCU_CLK", O), ("20", "I2C_EN", I), None, ("5", "XTI", I), ("4", "XTO", O)],
        right=[("13", "RFO1", O), ("15", "RFO2", O), ("22", "RFI1", I), ("23", "RFI2", I), None,
               ("9", "VDD_RF", "power_out"), ("14", "VDD_DR", P), ("11", "VDD_AM", "power_out"),
               ("7", "VDD_A", "power_out"), ("3", "VDD_D", "power_out"), ("24", "AGDC", "passive"), None,
               ("18", "AAT_A", O), ("19", "AAT_B", O), ("17", "EXT_LM", O), ("2", "TAD1", "passive"),
               ("25", "TAD2", "passive")],
        bottom=[("6", "GND_D", P), ("12", "GND_DR1", P), ("16", "GND_DR2", P), ("21", "VSS", P), ("26", "GND_A", P),
                ("33", "EP", "passive")], width=30.48,
        keywords="NFC RFID reader ISO14443 ISO15693 FeliCa")


def tfdu4101():
    """Vishay TFDU4101 IrDA SIR transceiver (data sheet rev. 2.5, pin description)."""
    P = "power_in"
    return make_ic(
        "TFDU4101", "U", "almanac:Vishay_TFDU4101_SideView", "https://www.vishay.com/docs/81288/tfdu4101.pdf",
        "IrDA SIR transceiver, 115.2 kbit/s, shutdown under 1 uA",
        left=[("6", "VCC1", P), ("1", "VCC2/IRED_A", P), None, ("3", "TXD", "input"), ("4", "RXD", "output"),
              ("5", "SD", "input")],
        right=[("2", "IRED_K", "no_connect"), ("7", "NC", "no_connect")],
        bottom=[("8", "GND", P)], width=20.32, keywords="IrDA infrared transceiver")


def lvc125():
    """74LVC125A quad buffer, 3-state, active-low OE (the '125 pinout), TSSOP-14; Ioff: high-Z and no input
    current with VCC at 0 V (partial power-down, in Nexperia's and TI's data sheets)."""
    I, O = "input", "tri_state"
    return make_ic(
        "74LVC125A", "U", "Package_SO:TSSOP-14_4.4x5mm_P0.65mm", "https://assets.nexperia.com/documents/data-sheet/74LVC125A.pdf",
        "Quad buffer/line driver, 3-state, 5 V tolerant, Ioff",
        left=[("1", "~{1OE}", I), ("2", "1A", I), None, ("4", "~{2OE}", I), ("5", "2A", I), None,
              ("10", "~{3OE}", I), ("9", "3A", I), None, ("13", "~{4OE}", I), ("12", "4A", I)],
        right=[None, ("3", "1Y", O), None, None, ("6", "2Y", O), None, None, ("8", "3Y", O), None, None,
               ("11", "4Y", O)],
        top=[("14", "VCC", "power_in")], bottom=[("7", "GND", "power_in")], width=15.24,
        keywords="buffer 3-state LVC")


def write_lib():
    os.makedirs(os.path.join(HERE, "lib"), exist_ok=True)
    with open(os.path.join(HERE, "lib", "almanac.kicad_sym"), "w") as f:
        f.write('(kicad_symbol_lib\n  (version 20241209)\n  (generator "almanac_gen")\n'
                '  (generator_version "10.0")\n')
        for sym in (pico_plus_2_w(), bq25185(), tps63802(), tps61099(), tps61160(), rv3032(), tca8418(), st25r3916b(), tfdu4101(), lvc125()):
            f.write(sym + "\n")
        f.write(")\n")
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
    r1 = (a[0] - 22.86, a[1] - 16.51)  # above the pin rows (GP0/GP1 run below it)
    s.wire(a, (r1[0], a[1]), s.pin_at("Device:R", r1, "2"))
    res("R1", "0", r1, "C17168", note="option A: 3V3_EN low (remove for option B)")
    s.power("power:GND", s.pin_at("Device:R", r1, "1"), rot=180)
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
    # Block 2: GP28 reads the battery divider (the ADC is GP42, joined to GP28 through 1 kOhm on the module).
    s.term(U, um, "34", "glabel", "BATT_ADC", length=7.62, shape="input")
    # Block 3: the display's bus (PIO: SCLK and SI on GP8/GP9, SCS a GPIO on GP22) and the front light's PWM on
    # GP27 (its ADC twin GP41 is kept floating by the firmware).
    for num, net in (("11", "LCD_SCLK"), ("12", "LCD_SI"), ("29", "LCD_SCS"), ("32", "FL_PWM")):
        s.term(U, um, num, "glabel", net, length=7.62, shape="output")
    # Block 5: the touch controller's PENIRQ on GP2 (the module's INT moved to the TCA8418 to make room).
    s.term(U, um, "4", "glabel", "TOUCH_PENIRQ", length=7.62, shape="input")
    # Block 6: WAKE_INT on GP3, the TCA8418's INT (and the NFC wake, block 8).
    s.term(U, um, "5", "glabel", "WAKE_INT", length=7.62, shape="input")
    # Block 7: spi0 to the microSD card (and the module connector, block 11), CS a GPIO.
    # Block 8: spi1 and IRQ to the NFC chip.
    for num, net, shape in (("10", "NFC_IRQ", "input"), ("14", "NFC_SCK", "output"), ("15", "NFC_MOSI", "output"),
                            ("16", "NFC_MISO", "input"), ("17", "NFC_CS", "output")):
        s.term(U, um, num, "glabel", net, length=7.62, shape=shape)
    # Block 9: the remote's LED and IrDA TXD on GP14, the IR receiver on GP15, IrDA RXD on GP21.
    for num, net, shape in (("19", "IR_TX", "output"), ("20", "IR_RX", "input"), ("27", "IRDA_RXD", "input")):
        s.term(U, um, num, "glabel", net, length=7.62, shape=shape)
    # Block 10: the buzzer on GP20, the brightness wheel on GP26 (ADC0 through the module's GP40).
    for num, net, shape in (("26", "BUZZER", "output"), ("31", "WHEEL_ADC", "input")):
        s.term(U, um, num, "glabel", net, length=7.62, shape=shape)
    # Block 11: the module connector's UART (uart0, GP0/GP1) and chip select (GP6).
    for num, net, shape in (("1", "EXP_TX", "output"), ("2", "EXP_RX", "input"), ("9", "EXP_CS", "output")):
        s.term(U, um, num, "glabel", net, length=7.62, shape=shape)
    for num, net, shape in (("21", "SPI0_MISO", "input"), ("22", "SD_CS", "output"), ("24", "SPI0_SCK", "output"),
                            ("25", "SPI0_MOSI", "output")):
        s.term(U, um, num, "glabel", net, length=7.62, shape=shape)

    # Ground's power flag (the battery, through passive parts, is its source); +3V3 is driven by block 2.
    s.power("power:GND", (226.06, 106.68))
    s.wire((226.06, 106.68), (233.68, 106.68))
    s.power("power:PWR_FLAG", (233.68, 106.68), rot=180)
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
    s.text("Pins: only those of the blocks drawn so far are wired here (1: power, RUN, I2C; 2: GP28 battery;\n"
           "3: GP8/GP9/GP22 display, GP27 front light; 5: GP2 touch; 6: GP3 wake;\n"
           "7: GP16-19 spi0 and the card; 8: GP7, GP10-13 NFC;\n"
           "9: GP14 IR LED + IrDA TXD, GP15 IR receiver, GP21 IrDA RXD;\n"
           "10: GP20 buzzer, GP26 wheel; 11: GP0/1 module UART, GP6 module CS). Each later block wires its own\n"
           "pins and changes firmware/devices/rev0/pins.h in the same commit (the plan: hardware/rev0/README.md).\n"
           "Reserved on the module: GP23/24/25/29 (radio), GP43 (VSYS sense), GP45 (BOOT), GP47 (PSRAM CS).\n"
           "USB data stays on the module's own USB-C. SWD is on its 3-pin JST connector.",
           (30.48, 195.58))
    s.text("Test points (docs/bringup.md): TP1 GND, TP2 +3V3, TP3 VBUS_USB, TP4 RUN, TP5 SDA, TP6 SCL;\n"
           "block 2 adds TP7 VBAT and TP8 VSYS, block 3 TP9 +5V_LCD.", (30.48, 215.9))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 2: power

def block2(path, page):
    s = Sheet("02_power", PROJECT, path, title="Rev 0: power", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 2 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("power", "PWR_FLAG"), ("Device", "R"),
                      ("Device", "C"), ("Device", "L"), ("Device", "D_Schottky"), ("Device", "D_TVS"),
                      ("Device", "Thermistor_NTC"), ("Connector_Generic", "Conn_01x02"),
                      ("Transistor_FET", "2N7002"), ("Transistor_FET", "AO3401A"),
                      ("Interface_Expansion", "TCA6408APW")):
        s.use(f"{lib}:{name}", stock(lib, name))
    s.use("almanac:BQ25185", bq25185())
    s.use("almanac:TPS63802", tps63802())

    def two(lib, ref, value, at, top, bot, fp, props=None, rot=0, length=2.54):
        """A two-pin part placed upright, pin 1 at the top: top/bot are term() arguments."""
        dx = 2.54 if rot == 0 else 3.81
        s.symbol(lib, ref, value, at, rot=rot, footprint=fp, props=props or {},
                 ref_at=(at[0] + dx, at[1] - 1.27), val_at=(at[0] + dx, at[1] + 1.27))
        n1, n2 = ("1", "2") if rot == 0 else ("2", "1")
        for n, t in ((n1, top), (n2, bot)):
            s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None, rot=rot, length=length,
                   shape=t[2] if len(t) > 2 else "bidirectional")

    R = lambda ref, v, at, top, bot, lcsc="", note="", fp=FP_R0402: two(  # noqa: E731
        "Device:R", ref, v, at, top, bot, fp, {k: x for k, x in (("LCSC", lcsc), ("Note", note)) if x})
    C = lambda ref, v, at, top, bot, lcsc="", note="", fp=FP_C0402: two(  # noqa: E731
        "Device:C", ref, v, at, top, bot, fp, {k: x for k, x in (("LCSC", lcsc), ("Note", note)) if x})
    G = ("gnd",)
    V3 = ("3v3",)
    lab = lambda n: ("label", n)  # noqa: E731
    glab = lambda n, shape="bidirectional": ("glabel", n, shape)  # noqa: E731

    # --- Inputs: USB (the module's VBUS) and the Qi receiver (block 12), each through a Schottky diode, so
    # neither feeds the other (and Qi never feeds a computer's USB port).
    for ref, net, y in (("D1", "VBUS_USB", 50.8), ("D2", "QI_5V", 68.58)):
        d = (46.99, y)
        s.symbol("Device:D_Schottky", ref, "B5819W", d, rot=180, footprint="Diode_SMD:D_SOD-123",
                 props={"LCSC": "C8598", "Note": "1 A 40 V; about 0.4 V at 0.4 A"},
                 ref_at=(d[0] - 2.54, d[1] - 2.54), val_at=(d[0] - 2.54, d[1] + 3.81))
        s.term("Device:D_Schottky", d, "2", "glabel", net, rot=180, length=7.62,
               shape="input" if net == "QI_5V" else "bidirectional")
        e = s.term("Device:D_Schottky", d, "1", "label", "VCHG_IN", rot=180, length=5.08)
        if ref == "D1":  # the diodes are passive: say this net has a source
            s.wire(e, (e[0], e[1] + 5.08))
            s.power("power:PWR_FLAG", (e[0], e[1] + 5.08), rot=180)
    # USB present: VBUS through 100k/150k (3.0 V at 5 V) to the TCA8418's ROW7 (block 6).
    R("R4", "100k", (33.02, 97.79), glab("VBUS_USB"), glab("VBUS_DET", "output"), lcsc="C25741")
    R("R5", "150k", (48.26, 97.79), glab("VBUS_DET", "output"), G, note="1%")

    # --- The charger (SLUSF65B section 7.2): 4.2 V, 500 mA input limit (USB 2.0's), 400 mA charge.
    u2 = (142.24, 63.5)
    s.symbol("almanac:BQ25185", "U2", "BQ25185", u2, footprint=bq_fp(),
             props={"MPN": "BQ25185DLHR"}, ref_at=(u2[0] - 13.97, u2[1] - 10.16),
             val_at=(u2[0] + 2.54, u2[1] - 10.16))
    B = "almanac:BQ25185"
    s.term(B, u2, "10", "label", "VCHG_IN")
    s.term(B, u2, "4", "gnd")
    s.term(B, u2, "7", "label", "ILIM")
    s.term(B, u2, "8", "label", "ISET")
    s.term(B, u2, "1", "glabel", "VSYS", shape="output")
    s.term(B, u2, "2", "glabel", "VBAT")
    s.term(B, u2, "9", "glabel", "CHG_STAT1", shape="output")
    s.term(B, u2, "3", "glabel", "CHG_STAT2", shape="output")
    s.term(B, u2, "6", "label", "TS")
    s.term(B, u2, "5", "gnd")
    s.term(B, u2, "11", "gnd")
    C("C3", "1uF", (93.98, 87.63), lab("VCHG_IN"), G, note="25 V, X5R, at IN", fp=FP_C0603)
    R("R6", "18k", (104.14, 87.63), lab("ILIM"), G, note="1%: 4.2 V, ILIM500 (Table 6-1)")
    R("R7", "1k", (114.3, 87.63), lab("ISET"), G, note="1%: 300 A*ohm / 1k = 300 mA (eq. 1), a basic part")
    s.symbol("Device:Thermistor_NTC", "RT1", "10k B3435", (124.46, 87.63), footprint=FP_R0402,
             props={"MPN": "NCP15XH103F03RC", "Note": "against the battery: charging stops when too hot or "
                    "cold (SLUSF65B 6.3.9)"})
    s.term("Device:Thermistor_NTC", (124.46, 87.63), "1", "label", "TS")
    s.term("Device:Thermistor_NTC", (124.46, 87.63), "2", "gnd")
    C("C4", "10uF", (167.64, 87.63), glab("VSYS"), G, lcsc="", note="25 V, X5R, at SYS", fp="Capacitor_SMD:C_0805_2012Metric")
    C("C5", "4.7uF", (180.34, 87.63), glab("VBAT"), G, note="10 V, at BAT", fp=FP_C0603)

    # --- 3.3 V: TPS63802 buck-boost (SLVSEU9D section 10.2), from VSYS, always on.
    u3 = (241.3, 63.5)
    T = "almanac:TPS63802"
    s.symbol(T, "U3", "TPS63802", u3, props={"MPN": "TPS63802DLAR", "Note": "footprint: VSON-HR 2x3 from the "
             "data sheet's land pattern (none in KiCad's library)"},
             ref_at=(u3[0] - 7.62, u3[1] - 12.7), val_at=(u3[0] + 2.54, u3[1] - 12.7))
    s.term(T, u3, "10", "glabel", "VSYS")
    s.term(T, u3, "1", "glabel", "VSYS")
    s.term(T, u3, "2", "gnd", length=5.08)
    s.term(T, u3, "3", "gnd")
    s.term(T, u3, "8", "gnd")
    s.term(T, u3, "9", "label", "SW1")
    s.term(T, u3, "7", "label", "SW2")
    s.term(T, u3, "6", "3v3", length=5.08)
    s.term(T, u3, "4", "label", "FB")
    s.term(T, u3, "5", "nc")
    two("Device:L", "L1", "0.47uH", (276.86, 60.96), lab("SW1"), lab("SW2"), "Inductor_SMD:L_Murata_DFE201610P",
        {"MPN": "DFE201612E-R47M", "Note": "Table 10-2: 0.47 uH, 5.5 A sat., 2.0 x 1.6 x 1.2 mm"})
    # 0.5 V x (1 + (220k + 200k) / 75k) = 3.30 V, 6.7 uA: basic and preferred values (one more resistor saves
    # two extended kinds); R9 stays at most 100k (10.2.2.5).
    R("R8", "220k", (302.26, 60.96), V3, lab("FB_HI"), note="1%, with R65: 420k (Table 10-5: 3.3 V)")
    R("R65", "200k", (289.56, 60.96), lab("FB_HI"), lab("FB"), note="1%, in series with R8")
    R("R9", "75k", (289.56, 76.2), lab("FB"), G, note="1%; at most 100k (10.2.2.5)")
    C("C6", "10uF", (226.06, 87.63), glab("VSYS"), G, note="6.3 V+, X5R, at VIN (Table 10-4)", fp=FP_C0603)
    C("C7", "22uF", (254.0, 87.63), V3, G, note="6.3 V+, X5R, at VOUT (Table 10-3)", fp=FP_C0603)

    # --- The battery (BL-5C style, its own protection circuit), the ESD diode at the connector, and the
    # meter header: take the jumper off and put the PPK2 in its place (docs/bringup.md).
    j1 = (38.1, 147.32)
    s.symbol("Connector_Generic:Conn_01x02", "J1", "Battery", j1, rot=180,
             footprint="Connector_JST:JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal",
             props={"Note": "Rev 0: a BL-5C holder's leads; pin 2 = BAT+, pin 1 = GND (check the lead)"},
             ref_at=(j1[0] - 2.54, j1[1] - 5.08), val_at=(j1[0] - 2.54, j1[1] + 5.08))
    s.term("Connector_Generic:Conn_01x02", j1, "2", "label", "BAT_CONN", rot=180, length=7.62)
    s.term("Connector_Generic:Conn_01x02", j1, "1", "gnd", rot=180, length=2.54)
    two("Device:D_TVS", "D3", "H5VLD3B", (63.5, 152.4), lab("BAT_CONN"), G, "Diode_SMD:D_SOD-323",
        {"Note": "ESD at the battery connector (CLAUDE.md §10 rule 4); 5 V standoff"}, rot=90)
    j2 = (83.82, 147.32)
    s.symbol("Connector_Generic:Conn_01x02", "J2", "Meter", j2, rot=180,
             footprint="Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical",
             props={"Note": "battery current: jumper fitted normally; PPK2 in series to measure"},
             ref_at=(j2[0] - 2.54, j2[1] - 5.08), val_at=(j2[0] - 2.54, j2[1] + 5.08))
    s.term("Connector_Generic:Conn_01x02", j2, "2", "label", "BAT_CONN", rot=180, length=5.08)
    e = s.term("Connector_Generic:Conn_01x02", j2, "1", "glabel", "VBAT", rot=180, length=15.24)
    s.power("power:PWR_FLAG", e)  # the battery is VBAT's source

    # --- The battery divider (decisions 2026-11-26): 1M/1M, switched on the battery side by Q1 only while
    # read (SENSE_EN from the expander), 100 nF at the pin (firmware: 250 ms settle).
    q1 = (137.16, 147.32)
    s.symbol("Transistor_FET:AO3401A", "Q1", "AO3401A", q1, rot=180, footprint=FP_SOT23, props={"LCSC": "C15127"},
             ref_at=(q1[0] - 7.62, q1[1] - 1.27), val_at=(q1[0] - 7.62, q1[1] + 1.27))
    s.term("Transistor_FET:AO3401A", q1, "2", "glabel", "VBAT", rot=180)
    s.term("Transistor_FET:AO3401A", q1, "3", "label", "BATT_TOP", rot=180)
    s.term("Transistor_FET:AO3401A", q1, "1", "label", "BATT_GATE", rot=180)
    R("R10", "1M", (114.3, 147.32), glab("VBAT"), lab("BATT_GATE"), lcsc="C26083", note="holds Q1 off")
    q2 = (177.8, 147.32)
    s.symbol("Transistor_FET:2N7002", "Q2", "2N7002", q2, footprint=FP_SOT23, props={"LCSC": "C8545"},
             ref_at=(q2[0] + 5.08, q2[1] - 1.27), val_at=(q2[0] + 5.08, q2[1] + 1.27))
    s.term("Transistor_FET:2N7002", q2, "1", "glabel", "SENSE_EN", shape="input", length=5.08)
    s.term("Transistor_FET:2N7002", q2, "3", "label", "BATT_GATE")
    s.term("Transistor_FET:2N7002", q2, "2", "gnd")
    R("R11", "1M", (200.66, 144.78), lab("BATT_TOP"), glab("BATT_ADC", "output"), lcsc="C26083", note="1%")
    R("R12", "1M", (213.36, 144.78), glab("BATT_ADC", "output"), G, lcsc="C26083", note="1%")
    C("C8", "100nF", (226.06, 144.78), glab("BATT_ADC", "output"), G, lcsc="C1525")

    # --- The power switches: a TCA6408A I2C output expander at 0x20 (hardware/rev0/README.md). Its pins start
    # as inputs, so every enable has a pull-down (1M: a few uA only while that rail is on) and the IrDA
    # shutdown a pull-up (off until driven low).
    u4 = (271.78, 160.02)
    X = "Interface_Expansion:TCA6408APW"
    s.symbol(X, "U4", "TCA6408APW", u4, footprint="Package_SO:TSSOP-16_4.4x5mm_P0.65mm",
             props={"MPN": "TCA6408APWR", "Note": "address 0x20 (ADDR low)"},
             ref_at=(u4[0] - 10.16, u4[1] - 15.24), val_at=(u4[0] + 6.35, u4[1] - 15.24))
    a, b = s.pin_at(X, u4, "1"), s.pin_at(X, u4, "16")
    top = a[1] - 5.08
    s.wire(a, (a[0], top), (b[0], top), b)
    s.power("power:+3V3", (a[0], top))
    s.term(X, u4, "8", "gnd")
    s.term(X, u4, "2", "gnd", length=5.08)
    s.term(X, u4, "3", "label", "XRESET", length=5.08)
    R("R21", "10k", (233.68, 165.1), V3, lab("XRESET"), lcsc="C25744", note="RESET to VCCI (SCPS192E pin table)")
    s.term(X, u4, "13", "nc")
    s.term(X, u4, "14", "glabel", "I2C_SCL", length=5.08)
    s.term(X, u4, "15", "glabel", "I2C_SDA", length=5.08)
    outs = [("4", "LCD_DISP"), ("5", "LCD_BOOST_EN"), ("6", "SD_PWR_EN"), ("7", "NFC_PWR_EN"), ("9", "IR_RX_PWR"),
            ("10", "IR_LED_EN"), ("11", "IRDA_SD"), ("12", "SENSE_EN")]
    for num, net in outs:
        s.term(X, u4, num, "glabel", net, length=5.08, shape="output")
    for i, (num, net) in enumerate(outs):
        at = (309.88 + 10.16 * i, 160.02)
        if net == "IRDA_SD":
            R(f"R{13 + i}", "100k", at, V3, glab(net, "output"), lcsc="C25741", note="IrDA off at reset")
        else:
            R(f"R{13 + i}", "1M", at, glab(net, "output"), G, lcsc="C26083", note="rail off at reset")
    C("C9", "100nF", (238.76, 139.7), V3, G, lcsc="C1525", note="at VCCI")
    C("C10", "100nF", (251.46, 139.7), V3, G, lcsc="C1525", note="at VCCP")

    # Rail test points (docs/bringup.md): the battery after the meter header, and the charger's output.
    s.use("Connector:TestPoint", stock("Connector", "TestPoint"))
    for ref, net, x in (("TP7", "VBAT", 330.2), ("TP8", "VSYS", 345.44)):
        s.glabel(net, (x, 63.5), 270)
        s.symbol("Connector:TestPoint", ref, net, (x, 63.5), footprint=FP_TP, in_bom=False,
                 ref_at=(x + 2.54, 60.96), val_at=(x + 2.54, 58.42), hide_val=True)
    s.text("Power path: USB (module VBUS) or Qi 5 V -> D1/D2 -> BQ25185 IN; SYS (4.5 V, or the battery) = VSYS ->\n"
           "TPS63802 -> +3V3 (the module's 3V3 pin, block 1, and every part). The charger runs the board from the\n"
           "input while charging. Sleep draw here (typical, from the data sheets): BQ25185 4 uA on battery,\n"
           "TPS63802 11 uA + its 5.5 uA divider, TCA6408A about 1 uA, Q1/Q2 off. The rails' enables: LCD_DISP,\n"
           "LCD_BOOST_EN (block 3), SD_PWR_EN (7), NFC_PWR_EN (8), IR_RX_PWR, IR_LED_EN, IRDA_SD (9), SENSE_EN\n"
           "(battery divider here, wheel in block 10). Charge status to the TCA8418 (block 6): CHG_STAT1/2, VBUS_DET.",
           (25.4, 205.74))
    s.text("Layout (user, CLAUDE.md §10): the TPS63802's input and output capacitors and inductor loop; the\n"
           "BQ25185's thermal pad (vias to ground); the battery connector. Part numbers marked LCSC are JLCPCB\n"
           "basic parts to confirm in the BOM pass.", (25.4, 236.22))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 3: the display, its 5 V boost, and the front light

def block3(path, page):
    s = Sheet("03_display", PROJECT, path, title="Rev 0: the display and the front light", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 3 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    for lib, name in (("power", "GND"), ("Device", "R"), ("Device", "C"), ("Device", "L"),
                      ("Device", "D_Schottky"), ("Connector_Generic", "Conn_01x02"),
                      ("Connector_Generic_MountingPin", "Conn_01x10_MountingPin"), ("Connector", "TestPoint")):
        s.use(f"{lib}:{name}", stock(lib, name))
    s.use("almanac:TPS61099", tps61099())
    s.use("almanac:TPS61160", tps61160())

    def two(lib, ref, value, at, top, bot, fp, props=None, rot=0, length=2.54):
        dx = 2.54 if rot == 0 else 3.81
        s.symbol(lib, ref, value, at, rot=rot, footprint=fp, props=props or {},
                 ref_at=(at[0] + dx, at[1] - 1.27), val_at=(at[0] + dx, at[1] + 1.27))
        n1, n2 = ("1", "2") if rot == 0 else ("2", "1")
        for n, t in ((n1, top), (n2, bot)):
            s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None, rot=rot, length=length,
                   shape=t[2] if len(t) > 2 else "bidirectional")

    def props(lcsc, note, mpn=""):
        return {k: x for k, x in (("LCSC", lcsc), ("MPN", mpn), ("Note", note)) if x}

    R = lambda ref, v, at, top, bot, lcsc="", note="", fp=FP_R0402: two(  # noqa: E731
        "Device:R", ref, v, at, top, bot, fp, props(lcsc, note))
    C = lambda ref, v, at, top, bot, lcsc="", note="", fp=FP_C0402: two(  # noqa: E731
        "Device:C", ref, v, at, top, bot, fp, props(lcsc, note))
    G = ("gnd",)
    lab = lambda n: ("label", n)  # noqa: E731
    glab = lambda n, shape="bidirectional": ("glabel", n, shape)  # noqa: E731
    V5 = glab("+5V_LCD")  # global labels on this sheet: their text sits on the wire, so 0.5 mm rows stay legible

    def gnd_pair(lib, at, a, b):
        """Pins a and b to one ground symbol: a's stub, then a wire through b's stub end."""
        ea = s.term(lib, at, a, "wire")
        eb = s.term(lib, at, b, "gnd")
        s.wire(ea, (ea[0], eb[1]), eb) if ea[0] != eb[0] else s.wire(ea, eb)

    # --- The panel: Sharp LS044Q7DH01 on its 10-pin 0.5 mm FPC (LCP2111038A section 4, 8-1, 9).
    j3 = (88.9, 76.2)
    J = "Connector_Generic_MountingPin:Conn_01x10_MountingPin"
    s.symbol(J, "J3", "LS044Q7DH01", j3, footprint="Connector_FFC-FPC:Molex_54548-1071_1x10-1MP_P0.5mm_Horizontal",
             props={"MPN": "Molex 54548-1071", "Note": "lower (bottom) contact as Sharp asks (LCP2111038A 8-1: SMK "
                    "CFP-4610-0150F / Molex 51441-1093H, the latter obsolete); check stock, and pin 1's end against "
                    "the panel's FPC at placement"},
             ref_at=(j3[0] - 2.54, j3[1] - 15.24), val_at=(j3[0] + 3.81, j3[1] + 21.59))
    fpc = [("1", glab("LCD_SCLK", "input")), ("2", glab("LCD_SI", "input")), ("3", glab("LCD_SCS", "input")),
           ("4", glab("LCD_EXTCOMIN")), ("5", glab("LCD_DISP", "input")), ("6", V5), ("7", V5),
           ("8", V5)]
    for num, t in fpc:
        s.term(J, j3, num, t[0], t[1] if len(t) > 1 else None, length=10.16,
               shape=t[2] if len(t) > 2 else "bidirectional")
    e9 = s.term(J, j3, "9", "wire", length=5.08)
    e10 = s.term(J, j3, "10", "wire", length=5.08)
    s.wire(e9, e10)
    s.wire(e10, (e10[0], e10[1] + 5.08))
    s.power("power:GND", (e10[0], e10[1] + 5.08))
    s.term(J, j3, "MP", "gnd")
    s.text("1 SCLK, 2 SI, 3 SCS (high = selected),\n4 EXTCOMIN, 5 DISP, 6 VDDA, 7 VDD,\n"
           "8 EXTMODE (high: COM inversion from\nEXTCOMIN), 9 VSS, 10 VSSA", (96.52, 60.96))
    C("C11", "1uF", (48.26, 111.76), V5, G, lcsc="C52923", note="at VDD (pin 7), section 9", fp=FP_C0402)
    C("C12", "1uF", (60.96, 111.76), V5, G, lcsc="C52923", note="at VDDA (pin 6), section 9", fp=FP_C0402)
    C("C13", "100nF", (73.66, 111.76), glab("LCD_DISP", "input"), G, lcsc="C1525", note="at DISP (ESD), section 9")
    # EXTCOMIN from the RTC's CLKOUT (block 4), set to 1 Hz by the firmware. The resistor limits what flows
    # into the panel's input while its 5 V is off, and while a fresh RV-3032 still puts out 32.768 kHz.
    R("R22", "10k", (30.48, 111.76), glab("RTC_CLKOUT", "input"), glab("LCD_EXTCOMIN"), lcsc="C25744",
      note="series, CLKOUT to EXTCOMIN (CLAUDE.md §8)")

    # --- +5V_LCD: TPS61099 adjustable boost from VSYS (SLVSD88M section 8.2, its memory-LCD example),
    # enabled by the expander (LCD_BOOST_EN, pulled down in block 2), fully disconnected when off.
    u5 = (205.74, 71.12)
    B = "almanac:TPS61099"
    s.symbol(B, "U5", "TPS61099", u5, props={"MPN": "TPS61099DRVR"},
             ref_at=(u5[0] - 5.08, u5[1] - 10.16), val_at=(u5[0] + 2.54, u5[1] - 10.16))
    s.term(B, u5, "6", "glabel", "VSYS", length=7.62)
    s.term(B, u5, "4", "glabel", "LCD_BOOST_EN", length=7.62, shape="input")
    s.term(B, u5, "5", "label", "SW_LCD", length=5.08)
    s.term(B, u5, "2", "glabel", "+5V_LCD", length=7.62)
    s.term(B, u5, "3", "label", "FB_LCD", length=7.62)
    gnd_pair(B, u5, "7", "1")
    two("Device:L", "L2", "2.2uH", (180.34, 50.8), glab("VSYS"), lab("SW_LCD"), "Inductor_SMD:L_Murata_DFE201610P",
        {"MPN": "DFE201610E-2R2M", "Note": "section 8.2.2.4: 2.2 uH for VOUT above 3 V"})
    # 1.0 V x (1 + (1M + 1M) / 470k) = 5.26 V, inside the panel's 4.8-5.5 V with tolerances: basic and preferred
    # values (one more resistor saves two extended kinds).
    R("R66", "1M", (261.62, 58.42), V5, lab("FB_LCD_HI"), note="1%, in series with R23")
    R("R23", "1M", (246.38, 68.58), lab("FB_LCD_HI"), lab("FB_LCD"), note="1%, with R66: 2M")
    s.wire((246.38, 74.93), (246.38, 82.55))  # R23's foot to R24's head
    R("R24", "470k", (246.38, 88.9), ("wire",), G, note="1%: 2 uA, 40 x the FB leakage at most (50 nA)")
    C("C14", "10uF", (170.18, 101.6), glab("VSYS"), G, lcsc="C19702", note="10 V+, X5R, at VIN", fp=FP_C0603)
    C("C15", "10uF", (259.08, 101.6), V5, G, lcsc="C15850", note="10 V+, X5R, at VOUT (2 x 10 uF, Figure 8-1)",
      fp=FP_C0805)
    C("C16", "10uF", (271.78, 101.6), V5, G, lcsc="C15850", note="10 V+, X5R, at VOUT", fp=FP_C0805)
    s.glabel("+5V_LCD", (287.02, 66.04), 270)
    s.symbol("Connector:TestPoint", "TP9", "+5V_LCD", (287.02, 66.04), footprint=FP_TP, in_bom=False,
             ref_at=(289.56, 63.5), val_at=(289.56, 60.96), hide_val=True)

    # --- The front light (decisions 2026-11-26): 4 white LEDs in one series string on a TPS61160 (SLVS791E,
    # the typical application), PWM dimming on CTRL from GP27 (5-100 kHz; the firmware uses 25 kHz). The
    # string sits at the screen's corners, off the board, on J4.
    u6 = (205.74, 157.48)
    F = "almanac:TPS61160"
    s.symbol(F, "U6", "TPS61160", u6, props={"MPN": "TPS61160DRVR"},
             ref_at=(u6[0] - 5.08, u6[1] - 12.7), val_at=(u6[0] + 2.54, u6[1] - 12.7))
    s.term(F, u6, "6", "glabel", "VSYS", length=7.62)
    s.term(F, u6, "5", "glabel", "FL_PWM", length=7.62, shape="input")
    s.term(F, u6, "2", "label", "FL_COMP", length=7.62)
    s.term(F, u6, "4", "label", "FL_SW", length=5.08)
    s.term(F, u6, "1", "label", "FL_FB", length=7.62)
    gnd_pair(F, u6, "7", "3")
    two("Device:L", "L3", "22uH", (180.34, 132.08), glab("VSYS"), lab("FL_SW"),
        "Inductor_SMD:L_Taiyo-Yuden_NR-30xx", {"MPN": "NR3015T220M", "Note": "8.2.1.2.2: 22 uH (10-22 uH); "
                                                 "about 0.5 A saturation is plenty for one 10 mA string"})
    d4 = (241.3, 142.24)
    s.symbol("Device:D_Schottky", "D4", "B5819W", d4, rot=180, footprint="Diode_SMD:D_SOD-123",
             props={"LCSC": "C8598", "Note": "40 V, above the 38 V open-LED limit"},
             ref_at=(d4[0] - 2.54, d4[1] - 2.54), val_at=(d4[0] - 2.54, d4[1] + 3.81))
    s.term("Device:D_Schottky", d4, "2", "label", "FL_SW", rot=180, length=5.08)
    s.term("Device:D_Schottky", d4, "1", "label", "FL_OUT", rot=180, length=5.08)
    C("C17", "1uF", (170.18, 185.42), glab("VSYS"), G, lcsc="C52923", note="25 V, X5R, at VIN (C1)", fp=FP_C0402)
    C("C18", "1uF", (264.16, 165.1), lab("FL_OUT"), G, note="50 V, X7R (C2): sees the 38 V open-LED limit "
      "when J4 is unplugged", fp=FP_C0805)
    C("C19", "220nF", (182.88, 185.42), lab("FL_COMP"), G, note="COMP (C3, section 8.2.1.2.4)")
    R("R25", "22", (251.46, 180.34), lab("FL_FB"), G, note="1%: 200 mV / 22 ohm = 9.1 mA at full duty (a basic part)")
    j4 = (284.48, 157.48)
    s.symbol("Connector_Generic:Conn_01x02", "J4", "Front light", j4,
             footprint="Connector_JST:JST_SH_SM02B-SRSS-TB_1x02-1MP_P1.00mm_Horizontal",
             props={"Note": "4 white LEDs in series at the screen's corners: pin 1 anode end, pin 2 cathode end"},
             ref_at=(j4[0] + 2.54, j4[1] - 2.54), val_at=(j4[0] + 2.54, j4[1] + 5.08))
    s.term("Connector_Generic:Conn_01x02", j4, "1", "label", "FL_OUT", length=7.62)
    s.term("Connector_Generic:Conn_01x02", j4, "2", "label", "FL_FB", length=7.62)

    s.text("Display power (LCP2111038A section 6-2): +5V_LCD up (LCD_BOOST_EN), pixel memory cleared, DISP high,\n"
           "EXTCOMIN running; off in the reverse order (drivers/lcd_sharp.c). The image is kept only while +5V_LCD\n"
           "is on, so the boost stays on while the device sleeps with the screen showing: panel about 50 uA at 5 V\n"
           "(still image), TPS61099 about 1 uA, its divider 2 uA. Off: the TPS61099 disconnects its output.\n"
           "SCLK, SI, SCS are driven low and DISP is pulled low while the panel is off, so nothing back-powers it.",
           (25.4, 205.74))
    s.text("Front light: GP27 PWM into CTRL (internal 800k pull-down); CTRL low for 2.5 ms shuts the TPS61160 down\n"
           "(under 1 uA). LED current 10 mA at full duty (R25 = 10 ohm gives 20 mA if the light is too dim).\n"
           "The PWM's low time (under 40 us at 25 kHz) stays far below the 260 us that would select EasyScale.\n"
           "Layout (user, CLAUDE.md §10): both boosts' input and output capacitor loops; the FPC at the panel's tail.",
           (25.4, 233.68))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 4: the clock

def block4(path, page):
    s = Sheet("04_clock", PROJECT, path, title="Rev 0: the clock", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 4 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("Device", "R"), ("Device", "C"),
                      ("Device", "C_Polarized"), ("Connector", "TestPoint")):
        s.use(f"{lib}:{name}", stock(lib, name))
    U = "almanac:RV-3032-C7"
    s.use(U, rv3032())

    def two(lib, ref, value, at, top, bot, fp, props=None):
        s.symbol(lib, ref, value, at, footprint=fp, props=props or {},
                 ref_at=(at[0] + 2.54, at[1] - 1.27), val_at=(at[0] + 2.54, at[1] + 1.27))
        for n, t in (("1", top), ("2", bot)):
            s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None, shape=t[2] if len(t) > 2 else "bidirectional")

    G, V3 = ("gnd",), ("3v3",)
    lab = lambda n: ("label", n)  # noqa: E731

    # The RV-3032-C7 (application manual 8.3: a capacitor as the backup source, charged by the trickle charger).
    u7 = (139.7, 88.9)
    s.symbol(U, "U7", "RV-3032-C7", u7, props={"MPN": "RV-3032-C7 32.768kHz 1ppm TA QC", "Note": "footprint: C7 "
             "package from the manual's land pattern (none in KiCad's library)"},
             ref_at=(u7[0] - 7.62, u7[1] - 12.7), val_at=(u7[0] + 2.54, u7[1] - 12.7))
    s.term(U, u7, "6", "3v3", length=5.08)
    s.term(U, u7, "1", "label", "VBACKUP", length=7.62)
    s.term(U, u7, "4", "label", "RTC_EVI", length=7.62)
    s.term(U, u7, "2", "glabel", "I2C_SDA", length=7.62)
    s.term(U, u7, "8", "glabel", "I2C_SCL", length=7.62)
    s.term(U, u7, "3", "glabel", "RTC_INT", length=7.62, shape="output")
    s.term(U, u7, "7", "glabel", "RTC_CLKOUT", length=7.62, shape="output")
    s.term(U, u7, "5", "gnd")
    two("Device:C", "C20", "100nF", (91.44, 124.46), V3, G, FP_C0402, {"LCSC": "C1525", "Note": "at VDD (8.3 note 2)"})
    two("Device:C", "C21", "100nF", (104.14, 124.46), lab("VBACKUP"), G, FP_C0402,
        {"LCSC": "C1525", "Note": "at VBACKUP (8.3 note 2)"})
    two("Device:C_Polarized", "C22", "CPH3225A", (119.38, 124.46), lab("VBACKUP"), G, "almanac:Seiko_CPH3225A",
        {"MPN": "CPH3225A", "Note": "Seiko 11 mF 3.3 V supercap, + to VBACKUP; footprint: check Seiko's land pattern "
         "(decisions 2026-11-25; MS621R cell as the replacement)"})
    two("Device:R", "R26", "10k", (73.66, 124.46), lab("RTC_EVI"), G, FP_R0402,
        {"LCSC": "C25744", "Note": "EVI never floating (2.2; 8.2 note 6)"})
    s.label("VBACKUP", (175.26, 124.46), 270)
    s.symbol("Connector:TestPoint", "TP10", "VBACKUP", (175.26, 124.46), footprint=FP_TP, in_bom=False,
             ref_at=(177.8, 121.92), val_at=(177.8, 119.38), hide_val=True)

    s.text("Backup (firmware: drivers/clock_rv3032.c, stored in the chip's EEPROM at first boot): Direct Switching\n"
           "Mode; the trickle charger fills the CPH3225A from VDD through the chip's diode and 7 kOhm (about 3.05 V,\n"
           "under its 3.3 V rating; never the charge pump). About 20-32 h of time-keeping without the battery.\n"
           "INT (open drain) goes to the TCA8418's COL7 (block 6), whose pull-up holds it: an alarm wakes the board\n"
           "through the keypad's INT. CLKOUT (1 Hz, off until the firmware starts it) is the display's EXTCOMIN\n"
           "through 10k on sheet 3. I2C pull-ups are on sheet 1. Draw: 160 nA typical.", (25.4, 160.02))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 5: touch

def block5(path, page):
    s = Sheet("05_touch", PROJECT, path, title="Rev 0: touch", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 5 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    T = "Driver_Display:TSC2007xPW"
    J = "Connector_Generic_MountingPin:Conn_01x04_MountingPin"
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("Device", "C"),
                      ("Connector_Generic_MountingPin", "Conn_01x04_MountingPin"), ("Driver_Display", "TSC2007xPW")):
        s.use(f"{lib}:{name}", stock(lib, name))

    # The TSC2007 (SBAS405A, Figure 19 and "Layout"): 0.1 uF at VDD/REF, plus 1 uF; address 0x48 (A0 = A1 = 0).
    u8 = (152.4, 88.9)
    s.symbol(T, "U8", "TSC2007IPW", u8, footprint="Package_SO:TSSOP-16_4.4x5mm_P0.65mm",
             props={"MPN": "TSC2007IPWR", "Note": "I2C 0x48 (A0, A1 low)"},
             ref_at=(u8[0] + 2.54, u8[1] - 16.51), val_at=(u8[0] + 2.54, u8[1] + 16.51))
    s.term(T, u8, "1", "3v3", length=5.08)
    s.term(T, u8, "6", "gnd")
    for num, net in (("2", "TOUCH_XP"), ("3", "TOUCH_YP"), ("4", "TOUCH_XM"), ("5", "TOUCH_YM")):
        s.term(T, u8, num, "label", net, length=10.16)
    s.term(T, u8, "10", "glabel", "TOUCH_PENIRQ", length=7.62, shape="output")
    s.term(T, u8, "11", "glabel", "I2C_SDA", length=7.62)
    s.term(T, u8, "12", "glabel", "I2C_SCL", length=7.62)
    s.term(T, u8, "14", "gnd", length=5.08)
    s.term(T, u8, "13", "gnd", length=7.62)
    s.term(T, u8, "16", "gnd", length=5.08)
    for c, v, x, note, fp in (("C23", "100nF", 109.22, "at VDD/REF, close to the pin", FP_C0402),
                              ("C24", "1uF", 121.92, "bulk (SBAS405A, Layout: 1-10 uF)", FP_C0402)):
        at = (x, 124.46)
        s.symbol("Device:C", c, v, at, footprint=fp, props={"LCSC": "C1525" if v == "100nF" else "C52923", "Note": note},
                 ref_at=(x + 2.54, at[1] - 1.27), val_at=(x + 2.54, at[1] + 1.27))
        s.term("Device:C", at, "1", "3v3")
        s.term("Device:C", at, "2", "gnd")

    # The 4-wire panel's tail: 1.0 mm FFC, 4 contacts (the order varies between panels: check the panel's sheet).
    j5 = (68.58, 88.9)
    s.symbol(J, "J5", "Touch panel", j5, rot=0,
             footprint="Connector_FFC-FPC:Molex_200528-0040_1x04-1MP_P1.00mm_Horizontal",
             props={"MPN": "200528-0040", "Note": "provisional: pitch, contact side and the X+/Y+/X-/Y- order to match "
                    "the panel chosen"},
             ref_at=(j5[0] - 2.54, j5[1] - 7.62), val_at=(j5[0] + 3.81, j5[1] + 10.16))
    for num, net in (("1", "TOUCH_XP"), ("2", "TOUCH_YP"), ("3", "TOUCH_XM"), ("4", "TOUCH_YM")):
        s.term(J, j5, num, "label", net, length=10.16)
    s.term(J, j5, "MP", "gnd")

    s.text("PENIRQ (pulled up inside the TSC2007, 50 or 90 kOhm) goes to GP2 alone and wakes the board.\n"
           "The TSC2007 draws under 1 uA between conversions, so it stays powered. Its enhanced ESD protection\n"
           "covers the panel lines (the panel sits inside the case; no TVS here). AUX is unused (to GND).",
           (25.4, 160.02))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 6: buttons

KEYS = {(0, 0): "POWER", (0, 1): "APP1", (0, 2): "APP2", (1, 0): "APP3", (1, 1): "APP4", (1, 2): "UP",
        (2, 0): "DOWN", (2, 1): "LEFT", (2, 2): "RIGHT", (0, 3): "VOL_UP", (1, 3): "VOL_DOWN"}  # pins.h KEYPAD_MAP
# On the right side, pressed from the edge (user, 2026-12-25): power and the volume keys, Omron B3U-3000P
SIDE_KEYS = {"POWER", "VOL_UP", "VOL_DOWN"}


def block6(path, page):
    s = Sheet("06_buttons", PROJECT, path, title="Rev 0: buttons", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 6 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("Device", "R"), ("Device", "C"), ("Device", "D"),
                      ("Switch", "SW_Push")):
        s.use(f"{lib}:{name}", stock(lib, name))
    T = "almanac:TCA8418"
    s.use(T, tca8418())

    # The TCA8418 (SCPS215G section 9): 0.1 uF at VCC, RESET pulled up, INT open drain pulled up (WAKE_INT,
    # which the NFC wake also pulls low, block 8). Its spare pins carry slow lines from other blocks.
    u9 = (101.6, 88.9)
    s.symbol(T, "U9", "TCA8418", u9, props={"MPN": "TCA8418RTWR", "Note": "I2C 0x34"},
             ref_at=(u9[0] - 7.62, u9[1] - 22.86), val_at=(u9[0] + 2.54, u9[1] - 22.86))
    s.term(T, u9, "21", "3v3", length=5.08)
    ea = s.term(T, u9, "25", "wire")
    eb = s.term(T, u9, "19", "gnd")
    s.wire(ea, (ea[0], eb[1]), eb) if ea[0] != eb[0] else s.wire(ea, eb)
    rows = [("8", "KROW0"), ("7", "KROW1"), ("6", "KROW2"), ("5", "KROW3")]
    for num, net in rows:
        s.term(T, u9, num, "label", net, length=10.16)
    for num, net, shape in (("4", "CHG_STAT1", "input"), ("3", "CHG_STAT2", "input"), ("2", "SD_DET", "input"),
                            ("1", "VBUS_DET", "input")):
        s.term(T, u9, num, "glabel", net, length=10.16, shape=shape)
    s.term(T, u9, "22", "glabel", "I2C_SDA", length=10.16)
    s.term(T, u9, "23", "glabel", "I2C_SCL", length=10.16)
    s.term(T, u9, "24", "glabel", "WAKE_INT", length=10.16, shape="output")
    s.term(T, u9, "20", "label", "KEY_RESET", length=10.16)
    for num, net in (("9", "KCOL0"), ("10", "KCOL1"), ("11", "KCOL2"), ("12", "KCOL3")):
        s.term(T, u9, num, "label", net, length=10.16)
    for num, net, shape in (("13", "VIB_EN", "output"), ("14", "QI_STAT", "input"), ("15", "EXP_DET", "input"),
                            ("16", "RTC_INT", "input"), ("17", "EXP_INT", "input"),
                            ("18", "EXP_PWR_EN", "output")):
        s.term(T, u9, num, "glabel", net, length=10.16, shape=shape)

    def two(lib, ref, value, at, top, bot, fp, props):
        s.symbol(lib, ref, value, at, footprint=fp, props=props,
                 ref_at=(at[0] + 2.54, at[1] - 1.27), val_at=(at[0] + 2.54, at[1] + 1.27))
        for n, t in (("1", top), ("2", bot)):
            s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None)

    two("Device:C", "C25", "100nF", (55.88, 139.7), ("3v3",), ("gnd",), FP_C0402, {"LCSC": "C1525", "Note": "at VCC"})
    two("Device:R", "R27", "47k", (40.64, 139.7), ("3v3",), ("glabel", "WAKE_INT"), FP_R0402,
        {"Note": "INT is open drain (SCPS215G pin table)"})
    two("Device:R", "R28", "10k", (25.4, 139.7), ("3v3",), ("label", "KEY_RESET"), FP_R0402,
        {"LCSC": "C25744", "Note": "RESET pulled up (SCPS215G pin table)"})

    # The 4 x 4 matrix (decisions 2026-11-26): a switch and a diode at every position, the 9 in KEYPAD_MAP
    # fitted. Rows have the TCA8418's pull-ups and columns are driven low one at a time (SCPS215G 9.1.1),
    # so each diode points from its row to its column: any combination of keys reads true.
    for r in range(4):
        for c in range(4):
            n = r * 4 + c
            x, y = 167.64 + c * 50.8, 50.8 + r * 33.02
            key = KEYS.get((r, c))
            sw, d = f"SW{n + 1}", f"D{n + 5}"
            side = key in SIDE_KEYS
            s.symbol("Switch:SW_Push", sw, key or "spare", (x, y),
                     footprint="Button_Switch_SMD:SW_SPST_B3U-3000P" if side else "Button_Switch_SMD:SW_SPST_PTS810",
                     props={**({"MPN": "B3U-3000P", "LCSC": "C963349", "Fit": "hand"} if side else
                               {"MPN": "PTS810 SJM 250 SMTR LFS"}),
                            "Note": f"row {r}, column {c}" + (": right side, pressed from the edge" if side else
                                                              "" if key else ": not fitted")},
                     in_bom=bool(key), dnp=not key,
                     ref_at=(x, y - 5.08), val_at=(x, y + 3.81))
            s.term("Switch:SW_Push", (x, y), "1", "label", f"KROW{r}", length=5.08)
            a = s.pin_at("Switch:SW_Push", (x, y), "2")
            dpos = (a[0] + 10.16, y)
            s.symbol("Device:D", d, "1N4148W", dpos, rot=180, footprint="Diode_SMD:D_SOD-123",
                     props={"LCSC": "C81598", "Note": "row to column"}, in_bom=bool(key), dnp=not key,
                     ref_at=(dpos[0], y - 3.81), val_at=(dpos[0], y + 3.81))
            s.wire(a, s.pin_at("Device:D", dpos, "2", 180))
            s.term("Device:D", dpos, "1", "label", f"KCOL{c}", rot=180, length=5.08)

    s.text("Spare pins: ROW4/5 CHG_STAT1/2 (block 2), ROW6 SD_DET (block 7), ROW7 VBUS_DET (block 2), COL4 VIB_EN\n"
           "(block 10), COL5 QI_STAT (block 12), COL6 EXP_DET (block 11), COL7 RTC_INT (block 4), COL8\n"
           "EXP_INT and COL9 EXP_PWR_EN (block 11). Status inputs use the TCA8418's own pull-ups (pins.h\n"
           "TCA_SPARE_PINS). Idle: the TCA8418 waits for a row to fall with its oscillator off (SCPS215G 8.4.2.1).\n"
           "The switches' places on the board follow the enclosure (the layout).", (25.4, 190.5))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 7: the microSD card

def block7(path, page):
    s = Sheet("07_card", PROJECT, path, title="Rev 0: the microSD card", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 7 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("Device", "R"), ("Device", "C"),
                      ("Power_Management", "TPS22917DBV"), ("Connector", "Micro_SD_Card_Det_Hirose_DM3AT"),
                      ("Connector", "TestPoint")):
        s.use(f"{lib}:{name}", stock(lib, name))

    def two(lib, ref, value, at, top, bot, fp, props, dnp=False):
        s.symbol(lib, ref, value, at, footprint=fp, props=props, in_bom=not dnp, dnp=dnp,
                 ref_at=(at[0] + 2.54, at[1] - 1.27), val_at=(at[0] + 2.54, at[1] + 1.27))
        for n, t in (("1", top), ("2", bot)):
            s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None, shape=t[2] if len(t) > 2 else "bidirectional")

    G, V3 = ("gnd",), ("3v3",)
    lab = lambda n: ("label", n)  # noqa: E731
    VSD = lab("SD_3V3")

    # The card's supply: a TPS22917 load switch (SLVSEJ5: 10 nA off, reverse blocking, quick output discharge
    # through R38 so a switched-off card is really at 0 V), ON from the expander (SD_PWR_EN, pulled
    # down in block 2 and by the switch's own smart pull-down).
    L = "Power_Management:TPS22917DBV"
    u10 = (76.2, 63.5)
    s.symbol(L, "U10", "TPS22917DBV", u10, footprint="Package_TO_SOT_SMD:SOT-23-6",
             props={"MPN": "TPS22917DBVR"}, ref_at=(u10[0] - 2.54, u10[1] - 10.16),
             val_at=(u10[0] + 5.08, u10[1] - 10.16))
    s.term(L, u10, "1", "3v3", length=5.08)
    s.term(L, u10, "3", "glabel", "SD_PWR_EN", length=7.62, shape="input")
    s.term(L, u10, "2", "gnd")
    s.term(L, u10, "6", "label", "SD_3V3", length=7.62)
    s.term(L, u10, "5", "label", "SD_QOD", length=7.62)
    s.term(L, u10, "4", "label", "SD_CT", length=7.62)
    two("Device:C", "C29", "1nF", (114.3, 91.44), V3, lab("SD_CT"), FP_C0402,
        {"Note": "not fitted: CT to VIN slows the turn-on if a card's inrush dips +3V3"}, dnp=True)
    two("Device:R", "R38", "100", (101.6, 91.44), VSD, lab("SD_QOD"), FP_R0402,
        {"LCSC": "C25076", "Note": "QOD resistor (pin table: VOUT to QOD), discharge through it and RPD"})
    two("Device:C", "C26", "1uF", (40.64, 91.44), V3, G, FP_C0402, {"LCSC": "C52923", "Note": "at VIN"})
    two("Device:C", "C27", "10uF", (127.0, 91.44), VSD, G, FP_C0603, {"LCSC": "C19702", "Note": "at the socket"})
    two("Device:C", "C28", "100nF", (139.7, 91.44), VSD, G, FP_C0402, {"LCSC": "C1525", "Note": "at the socket"})
    s.label("SD_3V3", (152.4, 86.36), 270)
    s.symbol("Connector:TestPoint", "TP11", "SD_3V3", (152.4, 86.36), footprint=FP_TP, in_bom=False,
             ref_at=(154.94, 83.82), val_at=(154.94, 81.28), hide_val=True)

    # The socket (Hirose DM3AT, push-push, with a detect switch) in SPI mode: DAT3 = CS, CMD = MOSI,
    # DAT0 = MISO. Series resistors on the lines the RP2350 drives; pull-ups to the card's own switched supply
    # (SD spec: CMD and DAT0-3 pulled up), so none draws while the card is off.
    J = "Connector:Micro_SD_Card_Det_Hirose_DM3AT"
    j6 = (279.4, 101.6)
    s.symbol(J, "J6", "microSD", j6, footprint="Connector_Card:microSD_HC_Hirose_DM3AT-SF-PEJM5",
             props={"MPN": "DM3AT-SF-PEJM5", "Note": "detect: DET_A to DET_B closed with a card in (check the "
                    "socket's sheet)"},
             ref_at=(j6[0] - 2.54, j6[1] - 22.86), val_at=(j6[0] + 7.62, j6[1] - 22.86))
    for num, net in (("1", "SD_DAT2"), ("2", "SD_DAT3"), ("3", "SD_CMD"), ("5", "SD_CLK"), ("7", "SPI0_MISO"),
                     ("8", "SD_DAT1"), ("10", "SD_DET")):
        if net in ("SPI0_MISO", "SD_DET"):
            s.term(J, j6, num, "glabel", net, length=12.7, shape="output")
        else:
            s.term(J, j6, num, "label", net, length=12.7)
    s.term(J, j6, "4", "label", "SD_3V3", length=12.7)
    s.power("power:GND", s.term(J, j6, "6", "wire", length=5.08), rot=270)  # sideways: DAT0 is the next row
    s.term(J, j6, "9", "gnd", length=5.08)
    s.term(J, j6, "SH", "gnd", length=5.08)
    for i, (ref, a, b) in enumerate((("R29", "SD_CS", "SD_DAT3"), ("R30", "SPI0_MOSI", "SD_CMD"),
                                     ("R31", "SPI0_SCK", "SD_CLK"))):
        two("Device:R", ref, "22", (190.5 + 12.7 * i, 63.5), ("glabel", a, "input"), lab(b), FP_R0402,
            {"LCSC": "C25092", "Note": "series: damps the edges"})
    for i, (ref, net) in enumerate((("R32", "SD_DAT3"), ("R33", "SD_CMD"), ("R34", "SPI0_MISO"), ("R35", "SD_DAT1"),
                                    ("R36", "SD_DAT2"))):
        t = ("glabel", net, "output") if net == "SPI0_MISO" else lab(net)
        two("Device:R", ref, "47k", (190.5 + 12.7 * i, 139.7), VSD, t, FP_R0402, {"Note": "to the card's supply"})
    two("Device:R", "R37", "1M", (254.0, 139.7), V3, ("glabel", "SD_DET", "output"), FP_R0402,
        {"LCSC": "C26083", "Note": "card detect pull-up (3 uA with a card in)"})

    s.text("Power: the card is off (SD_3V3 at 0 V, discharged by the switch) until the first /sd access and again\n"
           "SD_IDLE_MS after the last (drivers/card_sd.c); CS, SCK, MOSI are driven low while it is off. Card detect\n"
           "goes to the TCA8418's ROW6 (block 6), read before each access. spi0 is shared with the module\n"
           "connector (block 11): while a module uses SPI the card must be powered, or it would be fed through\n"
           "its inputs (the firmware keeps SPI for the card on Rev 0).", (25.4, 175.26))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 8: NFC

def block8(path, page):
    s = Sheet("08_nfc", PROJECT, path, title="Rev 0: NFC", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 8 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("Device", "R"), ("Device", "C"), ("Device", "L"),
                      ("Device", "Crystal_GND24"), ("Power_Management", "TPS22917DBV"), ("Transistor_FET", "2N7002"),
                      ("Connector_Generic", "Conn_01x02"), ("Connector", "TestPoint")):
        s.use(f"{lib}:{name}", stock(lib, name))
    N = "almanac:ST25R3916B"
    s.use(N, st25r3916b())

    def two(lib, ref, value, at, top, bot, fp, props, dnp=False, rot=0):
        dx = 2.54 if rot == 0 else 0
        dy = 0 if rot == 0 else -3.81
        s.symbol(lib, ref, value, at, rot=rot, footprint=fp, props=props, in_bom=not dnp, dnp=dnp,
                 ref_at=(at[0] + dx, at[1] - 1.27 + dy), val_at=(at[0] + dx, at[1] + 1.27 - dy))
        n1, n2 = ("1", "2") if rot == 0 else ("2", "1")
        for n, t in ((n1, top), (n2, bot)):
            s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None, rot=rot,
                   shape=t[2] if len(t) > 2 else "bidirectional")

    G, V3 = ("gnd",), ("3v3",)
    lab = lambda n: ("label", n)  # noqa: E731
    glab = lambda n, shape="bidirectional": ("glabel", n, shape)  # noqa: E731
    VN = lab("NFC_3V3")
    C = lambda ref, v, at, top, bot, note, lcsc="", fp=FP_C0402, dnp=False: two(  # noqa: E731
        "Device:C", ref, v, at, top, bot, fp, {k: x for k, x in (("LCSC", lcsc), ("Note", note)) if x}, dnp=dnp)
    R = lambda ref, v, at, top, bot, note, lcsc="", dnp=False: two(  # noqa: E731
        "Device:R", ref, v, at, top, bot, FP_R0402, {k: x for k, x in (("LCSC", lcsc), ("Note", note)) if x}, dnp=dnp)

    # The chip's supply: a TPS22917 load switch (as block 7), ON from the expander's NFC_PWR_EN: fully off
    # unless reading, listening or "Wake on NFC tap" (CLAUDE.md §3).
    L = "Power_Management:TPS22917DBV"
    u12 = (50.8, 50.8)
    s.symbol(L, "U12", "TPS22917DBV", u12, footprint="Package_TO_SOT_SMD:SOT-23-6", props={"MPN": "TPS22917DBVR"},
             ref_at=(u12[0] - 2.54, u12[1] - 10.16), val_at=(u12[0] + 5.08, u12[1] - 10.16))
    s.term(L, u12, "1", "3v3", length=5.08)
    s.term(L, u12, "3", "glabel", "NFC_PWR_EN", length=7.62, shape="input")
    s.term(L, u12, "2", "gnd")
    s.term(L, u12, "6", "label", "NFC_3V3", length=7.62)
    s.term(L, u12, "5", "label", "NFC_QOD", length=7.62)
    s.term(L, u12, "4", "nc")
    R("R41", "100", (86.36, 50.8), VN, lab("NFC_QOD"), "QOD resistor", lcsc="C25076")
    C("C53", "1uF", (25.4, 78.74), V3, G, "at the switch's VIN", lcsc="C52923")
    s.label("NFC_3V3", (99.06, 45.72), 270)
    s.symbol("Connector:TestPoint", "TP12", "NFC_3V3", (99.06, 45.72), footprint=FP_TP, in_bom=False,
             ref_at=(101.6, 43.18), val_at=(101.6, 40.64), hide_val=True)

    # The ST25R3916B (DS13541 Figure 2, differential antenna; regulators' blocking 2.2 uF + 10 nF, VDD_AM
    # 2.2 uF + 22 nF, AGDC 1 uF + 10 nF, section 4.2.10). 3.3 V supply mode (the firmware sets sup3V).
    u11 = (165.1, 127.0)
    s.symbol(N, "U11", "ST25R3916B", u11, props={"MPN": "ST25R3916B-AQWT", "Note": "check the thermal pad size "
             "against ST's package drawing"},
             ref_at=(u11[0] - 7.62, u11[1] - 27.94), val_at=(u11[0] + 2.54, u11[1] - 27.94))
    for num in ("8", "10", "1"):
        s.term(N, u11, num, "label", "NFC_3V3", length=10.16)
    for num, net, shape in (("29", "NFC_CS", "input"), ("30", "NFC_SCK", "input"), ("31", "NFC_MOSI", "input"),
                            ("32", "NFC_MISO", "output"), ("27", "NFC_IRQ", "output")):
        s.term(N, u11, num, "glabel", net, length=10.16, shape=shape)
    s.term(N, u11, "28", "nc")
    s.term(N, u11, "20", "gnd", length=5.08)  # SPI
    s.term(N, u11, "5", "label", "NFC_XTI", length=10.16)
    s.term(N, u11, "4", "label", "NFC_XTO", length=10.16)
    for num, net in (("13", "NFC_RFO1"), ("15", "NFC_RFO2"), ("22", "NFC_RFI1"), ("23", "NFC_RFI2"),
                     ("9", "NFC_VRF"), ("14", "NFC_VRF"), ("11", "NFC_VAM"), ("7", "NFC_VA"), ("3", "NFC_VD"),
                     ("24", "NFC_AGDC")):
        s.term(N, u11, num, "label", net, length=10.16)
    for num in ("18", "19", "17", "2", "25"):
        s.term(N, u11, num, "nc")
    ends = [s.term(N, u11, num, "wire") for num in ("6", "12", "16", "21", "26", "33")]
    for a, b in zip(ends, ends[1:]):
        s.wire(a, b)
    s.power("power:GND", ends[0])

    caps = [("C30", "10uF", VN, "NFC_3V3 bulk", "C19702", FP_C0603), ("C31", "100nF", VN, "at VDD", "C1525", FP_C0402),
            ("C32", "100nF", VN, "at VDD_TX", "C1525", FP_C0402), ("C33", "100nF", VN, "at VDD_IO", "C1525", FP_C0402),
            ("C34", "2.2uF", lab("NFC_VRF"), "VDD_RF/VDD_DR", "C12530", FP_C0402),
            ("C35", "10nF", lab("NFC_VRF"), "VDD_RF/VDD_DR", "C15195", FP_C0402),
            ("C36", "2.2uF", lab("NFC_VAM"), "VDD_AM", "C12530", FP_C0402),
            ("C37", "22nF", lab("NFC_VAM"), "VDD_AM (AWS)", "", FP_C0402),
            ("C38", "2.2uF", lab("NFC_VA"), "VDD_A", "C12530", FP_C0402),
            ("C39", "10nF", lab("NFC_VA"), "VDD_A", "C15195", FP_C0402),
            ("C40", "2.2uF", lab("NFC_VD"), "VDD_D", "C12530", FP_C0402),
            ("C41", "10nF", lab("NFC_VD"), "VDD_D", "C15195", FP_C0402),
            ("C42", "1uF", lab("NFC_AGDC"), "AGDC", "C52923", FP_C0402),
            ("C43", "10nF", lab("NFC_AGDC"), "AGDC", "C15195", FP_C0402)]
    for i, (ref, v, top, note, lcsc, fp) in enumerate(caps):
        C(ref, v, (114.3 + 12.7 * i, 190.5), top, G, note, lcsc=lcsc, fp=fp)

    # 27.12 MHz crystal (section 4.2.6).
    y1 = (93.98, 147.32)
    s.symbol("Device:Crystal_GND24", "Y1", "27.12MHz", y1, footprint="Crystal:Crystal_SMD_2016-4Pin_2.0x1.6mm",
             props={"Note": "load capacitors for its CL"},
             ref_at=(y1[0], y1[1] - 6.35), val_at=(y1[0], y1[1] + 6.35))
    s.term("Device:Crystal_GND24", y1, "1", "label", "NFC_XTI", length=5.08)
    s.term("Device:Crystal_GND24", y1, "3", "label", "NFC_XTO", length=5.08)
    s.term("Device:Crystal_GND24", y1, "2", "gnd")
    s.term("Device:Crystal_GND24", y1, "4", "gnd")
    C("C44", "15pF", (73.66, 162.56), lab("NFC_XTI"), G, "crystal load, CL 10 pF (tune)")
    C("C45", "15pF", (114.3, 162.56), lab("NFC_XTO"), G, "crystal load, CL 10 pF (tune)")

    # The antenna network, one half per driver: EMC filter L0/C0 (cut-off near 15 MHz), then the series and
    # parallel matching capacitors to the antenna on its flex (J7), and the receiver's coupling capacitors.
    # Values are starting points: they are tuned with the real antenna (ST's NFC matching tool, AN5276).
    for k, (rfo, rfi, f, ant, y, refs) in enumerate((
            ("NFC_RFO1", "NFC_RFI1", "NFC_F1", "NFC_ANT1", 50.8, ("L4", "C46", "C48", "C50", "C52")),
            ("NFC_RFO2", "NFC_RFI2", "NFC_F2", "NFC_ANT2", 88.9, ("L5", "C47", "C49", "C51", "C54")))):
        lr, c0, cs, cp, crx = refs
        two("Device:L", lr, "470nH", (241.3, y), lab(f), lab(rfo), "Inductor_SMD:L_0603_1608Metric",
            {"MPN": "LQW18ANR47G00", "Note": "EMC filter L0 (Isat over 0.5 A)"}, rot=90)
        C(c0, "270pF", (264.16, y + 10.16), lab(f), G, "EMC filter C0 (tune)")
        two("Device:C", cs, "68pF", (284.48, y), lab(ant), lab(f), FP_C0402, {"Note": "series matching Cs (tune)"},
            rot=90)
        C(cp, "150pF", (304.8, y + 10.16), lab(ant), G, "parallel matching Cp (tune)")
        two("Device:C", crx, "47pF", (246.38, y + 22.86), lab(rfi), lab(f), FP_C0402,
            {"Note": "receiver coupling (tune)"}, rot=90)
    j7 = (337.82, 71.12)
    s.symbol("Connector_Generic:Conn_01x02", "J7", "NFC antenna", j7,
             footprint="Connector_JST:JST_SH_SM02B-SRSS-TB_1x02-1MP_P1.00mm_Horizontal",
             props={"Note": "the antenna loop on its flex at the top of the back (decisions 2026-11-26)"},
             ref_at=(j7[0] + 2.54, j7[1] - 2.54), val_at=(j7[0] + 2.54, j7[1] + 5.08))
    s.term("Connector_Generic:Conn_01x02", j7, "1", "label", "NFC_ANT1", length=7.62)
    s.term("Connector_Generic:Conn_01x02", j7, "2", "label", "NFC_ANT2", length=7.62)

    # Wake on NFC tap: IRQ (push-pull, active high, from VDD_IO) also turns on a 2N7002 that pulls WAKE_INT low,
    # so the chip wakes the board on the keypad's line (docs/power.md). Gate pulled down: off with the chip off.
    q3 = (60.96, 101.6)
    s.symbol("Transistor_FET:2N7002", "Q3", "2N7002", q3, footprint=FP_SOT23, props={"LCSC": "C8545"},
             ref_at=(q3[0] + 5.08, q3[1] - 1.27), val_at=(q3[0] + 5.08, q3[1] + 1.27))
    s.term("Transistor_FET:2N7002", q3, "1", "glabel", "NFC_IRQ", shape="input", length=7.62)
    s.term("Transistor_FET:2N7002", q3, "3", "glabel", "WAKE_INT", shape="output")
    s.term("Transistor_FET:2N7002", q3, "2", "gnd")
    R("R42", "1M", (38.1, 116.84), glab("NFC_IRQ", "input"), G, "gate pull-down: Q3 off with the chip off",
      lcsc="C26083")

    s.text("Power: NFC_3V3 is off (discharged) unless the firmware reads, listens or arms Wake on NFC tap; SCLK, MOSI\n"
           "and BSS are driven low while it is off and IRQ (GP7) has no pull, so nothing feeds the chip. The antenna\n"
           "loop sits on a flex with its own ferrite at least 10 mm from the Qi coil (block 12). The matching values\n"
           "(marked tune) are set with the antenna at bring-up. MCU_CLK, AAT_A/B, EXT_LM, TAD1/2 are unused.",
           (25.4, 223.52))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 9: infrared

def block9(path, page):
    s = Sheet("09_infrared", PROJECT, path, title="Rev 0: infrared", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 9 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("Device", "R"), ("Device", "C"), ("Device", "LED"),
                      ("Transistor_FET", "AO3400A"), ("Power_Management", "TPS22917DBV"),
                      ("Interface_Optical", "TSOP382xx"), ("Connector", "TestPoint"), ("power", "PWR_FLAG")):
        s.use(f"{lib}:{name}", stock(lib, name))
    T = "almanac:TFDU4101"
    s.use(T, tfdu4101())

    def two(lib, ref, value, at, top, bot, fp, props, dnp=False):
        s.symbol(lib, ref, value, at, footprint=fp, props=props, in_bom=not dnp, dnp=dnp,
                 ref_at=(at[0] + 2.54, at[1] - 1.27), val_at=(at[0] + 2.54, at[1] + 1.27))
        for n, t in (("1", top), ("2", bot)):
            s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None, shape=t[2] if len(t) > 2 else "bidirectional")

    G, V3 = ("gnd",), ("3v3",)
    lab = lambda n: ("label", n)  # noqa: E731
    glab = lambda n, shape="bidirectional": ("glabel", n, shape)  # noqa: E731
    C = lambda ref, v, at, top, bot, note, lcsc="", fp=FP_C0402: two(  # noqa: E731
        "Device:C", ref, v, at, top, bot, fp, {k: x for k, x in (("LCSC", lcsc), ("Note", note)) if x})
    R = lambda ref, v, at, top, bot, note, lcsc="", fp=FP_R0402: two(  # noqa: E731
        "Device:R", ref, v, at, top, bot, fp, {k: x for k, x in (("LCSC", lcsc), ("Note", note)) if x})

    # The remote's LED: its supply through a TPS22917 (IR_LED_EN from the expander; on only to send), the
    # LED and its resistor, an AO3400A low-side switch keyed by the 38 kHz carrier on GP14.
    L = "Power_Management:TPS22917DBV"
    u13 = (50.8, 50.8)
    s.symbol(L, "U13", "TPS22917DBV", u13, footprint="Package_TO_SOT_SMD:SOT-23-6", props={"MPN": "TPS22917DBVR"},
             ref_at=(u13[0] - 2.54, u13[1] - 10.16), val_at=(u13[0] + 5.08, u13[1] - 10.16))
    s.term(L, u13, "1", "3v3", length=5.08)
    s.term(L, u13, "3", "glabel", "IR_LED_EN", length=7.62, shape="input")
    s.term(L, u13, "2", "gnd")
    s.term(L, u13, "6", "label", "IR_LED_V", length=7.62)
    s.term(L, u13, "5", "label", "IR_LED_QOD", length=7.62)
    s.term(L, u13, "4", "nc")
    R("R43", "100", (86.36, 50.8), lab("IR_LED_V"), lab("IR_LED_QOD"), "QOD resistor", lcsc="C25076")
    C("C55", "1uF", (25.4, 78.74), V3, G, "at the switch's VIN", lcsc="C52923")
    C("C56", "10uF", (99.06, 78.74), lab("IR_LED_V"), G, "carries the LED's pulses", lcsc="C19702", fp=FP_C0603)
    s.symbol("Device:R", "R44", "15", (127.0, 43.18), footprint="Resistor_SMD:R_0805_2012Metric",
             props={"Note": "about 130 mA peak at 1.35 V; 0805 for the pulses"},
             ref_at=(129.54, 41.91), val_at=(129.54, 44.45))
    s.term("Device:R", (127.0, 43.18), "1", "label", "IR_LED_V")
    r44_b = s.term("Device:R", (127.0, 43.18), "2", "wire")
    s.symbol("Device:LED", "D21", "IR 940nm", (127.0, 76.2), rot=90,
             footprint="LED_SMD:LED_1206_3216Metric",
             props={"MPN": "Everlight IR19-315C/TR8 or similar, 940 nm, 100 mA+ peak",
                    "Note": "at the top edge, aimed forward"},
             ref_at=(133.35, 74.93), val_at=(133.35, 77.47))
    s.wire(r44_b, s.term("Device:LED", (127.0, 76.2), "2", "wire", rot=90))
    d21_k = s.term("Device:LED", (127.0, 76.2), "1", "wire", rot=90)
    q4 = (124.46, 114.3)
    s.symbol("Transistor_FET:AO3400A", "Q4", "AO3400A", q4, footprint=FP_SOT23, props={"LCSC": "C20917"},
             ref_at=(q4[0] + 5.08, q4[1] - 1.27), val_at=(q4[0] + 5.08, q4[1] + 1.27))
    s.wire(d21_k, s.term("Transistor_FET:AO3400A", q4, "3", "wire"))
    s.term("Transistor_FET:AO3400A", q4, "2", "gnd")
    s.term("Transistor_FET:AO3400A", q4, "1", "label", "IR_GATE", length=5.08)
    two("Device:R", "R45", "100", (99.06, 127.0), glab("IR_TX", "input"), lab("IR_GATE"), FP_R0402,
        {"LCSC": "C25076", "Note": "gate"})
    R("R46", "100k", (111.76, 132.08), lab("IR_GATE"), G, "off while GP14 floats", lcsc="C25741")

    # The receiver (Vishay TSOP38238, 38 kHz), powered from the expander's IR_RX_PWR through the data sheet's
    # RC filter; its output (internal pull-up to VS) to GP15, which has no pull while it is off.
    X = "Interface_Optical:TSOP382xx"
    u14 = (200.66, 63.5)
    s.symbol(X, "U14", "TSOP38238", u14, footprint="OptoDevice:Vishay_MINICAST-3Pin",
             props={"MPN": "TSOP38238", "Note": "or a cheaper 38 kHz receiver with the same pins"},
             ref_at=(u14[0] - 2.54, u14[1] - 10.16), val_at=(u14[0] + 5.08, u14[1] - 10.16))
    s.term(X, u14, "1", "glabel", "IR_RX", length=7.62, shape="output")
    s.term(X, u14, "2", "gnd")
    s.term(X, u14, "3", "label", "IR_RX_VS", length=5.08)
    R("R47", "100", (172.72, 50.8), glab("IR_RX_PWR", "input"), lab("IR_RX_VS"), "supply filter (data sheet)",
      lcsc="C25076")
    C("C57", "1uF", (187.96, 88.9), ("flag", "IR_RX_VS"), G, "supply filter", lcsc="C52923")

    # IrDA: Vishay TFDU4101 from its recommended circuit (R1 22 ohm, C1 4.7 uF on the LED; R2 47 ohm, C2 100 nF
    # on VCC1). Always powered: shut down by SD (pulled up 100k in block 2, < 1 uA); TXD is GP14, ignored
    # while shut down.
    u15 = (213.36, 139.7)
    s.symbol(T, "U15", "TFDU4101", u15, props={"MPN": "TFDU4101-TR3", "Note": "side-view footprint (Vishay Fig. 4): "
             "lenses at the top edge, beside the remote's LED"},
             ref_at=(u15[0] - 2.54, u15[1] - 12.7), val_at=(u15[0] + 5.08, u15[1] - 12.7))
    s.term(T, u15, "6", "label", "IRDA_VCC1", length=7.62)
    s.term(T, u15, "1", "label", "IRDA_VCC2", length=7.62)
    s.term(T, u15, "3", "glabel", "IR_TX", length=7.62, shape="input")
    s.term(T, u15, "4", "glabel", "IRDA_RXD", length=7.62, shape="output")
    s.term(T, u15, "5", "glabel", "IRDA_SD", length=7.62, shape="input")
    s.term(T, u15, "2", "nc")
    s.term(T, u15, "7", "nc")
    s.term(T, u15, "8", "gnd")
    R("R48", "47", (160.02, 167.64), V3, lab("IRDA_VCC1"), "R2 (supply filter)", lcsc="C25118")
    C("C58", "100nF", (175.26, 167.64), ("flag", "IRDA_VCC1"), G, "C2, at the pins", lcsc="C1525")
    R("R49", "22", (254.0, 167.64), V3, lab("IRDA_VCC2"), "R1: under the IrDA intensity limit", lcsc="C25092")
    C("C59", "4.7uF", (269.24, 167.64), ("flag", "IRDA_VCC2"), G, "C1", lcsc="C19666", fp=FP_C0603)

    s.text("Power: the LED's supply is on only to send (IR_LED_EN), the receiver only while learning (IR_RX_PWR), the\n"
           "TFDU4101 shut down by SD unless beaming (70 uA idle when on). GP14 is the remote's carrier and IrDA's TXD:\n"
           "the drivers take turns (ir_pio.c, irda_pio.c); while IrDA is on the LED's supply is off.",
           (25.4, 205.74))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 10: sound and feel

def block10(path, page, buzzer=True):
    """buzzer=False: Rev 1, which beeps through its speakers (user, 2026-12-28), draws it without the buzzer."""
    with_buzzer = buzzer
    s = Sheet("10_sound", PROJECT, path, title="Rev 0: buzzer, vibration, brightness wheel" if buzzer else
              "Rev 0: vibration, brightness wheel", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 10 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("Device", "R"), ("Device", "C"), ("Device", "D"),
                      ("Device", "Buzzer"), ("Device", "R_Potentiometer"), ("Transistor_FET", "AO3400A"),
                      ("Connector_Generic", "Conn_01x02"), ("Connector_Generic", "Conn_01x03")):
        s.use(f"{lib}:{name}", stock(lib, name))

    def two(lib, ref, value, at, top, bot, fp, props):
        s.symbol(lib, ref, value, at, footprint=fp, props=props,
                 ref_at=(at[0] + 2.54, at[1] - 1.27), val_at=(at[0] + 2.54, at[1] + 1.27))
        for n, t in (("1", top), ("2", bot)):
            s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None, shape=t[2] if len(t) > 2 else "bidirectional")

    G, V3 = ("gnd",), ("3v3",)
    lab = lambda n: ("label", n)  # noqa: E731
    glab = lambda n, shape="bidirectional": ("glabel", n, shape)  # noqa: E731

    def switch(x, load, drain, gate, src, refs, note):
        """A load from +3V3 to an AO3400A, a diode across it for the coil's kick, gate resistor and pull-down."""
        q, rg, rpd, d = refs
        load(x, drain)
        dx = x + 35.56
        s.symbol("Device:D", d, "1N4148W", (dx, 63.5), rot=270, footprint="Diode_SMD:D_SOD-123",
                 props={"LCSC": "C81598", "Note": "across the coil"}, ref_at=(dx + 2.54, 62.23),
                 val_at=(dx + 2.54, 64.77))
        s.term("Device:D", (dx, 63.5), "1", "3v3", rot=270)
        s.term("Device:D", (dx, 63.5), "2", "label", drain, rot=270)
        qa = (x - 2.54, 96.52)
        s.symbol("Transistor_FET:AO3400A", q, "AO3400A", qa, footprint=FP_SOT23, props={"LCSC": "C20917"},
                 ref_at=(qa[0] + 5.08, qa[1] - 1.27), val_at=(qa[0] + 5.08, qa[1] + 1.27))
        s.term("Transistor_FET:AO3400A", qa, "3", "label", drain)
        s.term("Transistor_FET:AO3400A", qa, "2", "gnd")
        s.term("Transistor_FET:AO3400A", qa, "1", "label", gate, length=5.08)
        two("Device:R", rg, "100", (x - 27.94, 109.22), src, lab(gate), FP_R0402, {"LCSC": "C25076", "Note": note})
        two("Device:R", rpd, "100k", (x - 15.24, 114.3), lab(gate), G, FP_R0402,
            {"LCSC": "C25741", "Note": "off while the pin floats"})

    # The buzzer: a magnetic transducer (CUI CMT-8504, 3.6 V; passive: the PWM gives the tone), keyed by GP20.
    def buzzer(x, drain):
        s.symbol("Device:Buzzer", "BZ1", "CMT-8504-100-SMT", (x, 63.5),
                 footprint="Buzzer_Beeper:MagneticBuzzer_CUI_CMT-8504-100-SMT",
                 props={"MPN": "CMT-8504-100-SMT", "Note": "check its current at 3.3 V (about 100 mA max)"},
                 ref_at=(x + 5.08, 60.96), val_at=(x + 5.08, 66.04))
        s.term("Device:Buzzer", (x, 63.5), "1", "3v3")
        s.term("Device:Buzzer", (x, 63.5), "2", "label", drain)
    if with_buzzer:
        switch(63.5, buzzer, "BZ_K", "BZ_GATE", glab("BUZZER", "input"), ("Q5", "R50", "R51", "D22"),
               "gate (GP20 PWM)")

    # The vibration motor (a 10 mm coin motor, about 80 mA at 3 V, glued in the case) on J8, keyed by the
    # TCA8418's COL4 (VIB_EN, block 6), 100 nF across it against brush noise.
    def motor(x, drain):
        s.symbol("Connector_Generic:Conn_01x02", "J8", "vibration motor", (x, 63.5),
                 footprint="Connector_JST:JST_SH_SM02B-SRSS-TB_1x02-1MP_P1.00mm_Horizontal",
                 props={"Note": "pin 1 the motor's red lead (+)"}, ref_at=(x + 2.54, 60.96), val_at=(x + 2.54, 68.58))
        s.term("Connector_Generic:Conn_01x02", (x, 63.5), "1", "3v3")
        s.term("Connector_Generic:Conn_01x02", (x, 63.5), "2", "label", drain, length=7.62)
        two("Device:C", "C60", "100nF", (x + 53.34, 63.5), V3, lab(drain), FP_C0402,
            {"LCSC": "C1525", "Note": "across the motor"})
    switch(152.4, motor, "VIB_K", "VIB_GATE", glab("VIB_EN", "input"), ("Q6", "R52", "R53", "D23"),
           "gate (TCA8418 COL4)")

    # The brightness wheel: a side thumbwheel potentiometer fed from SENSE_EN (the expander's P7, also the
    # battery divider's switch) only while it is read; its wiper to GP26, read through the module's GP40.
    # On Rev 0 the wheel sits in the case and plugs into J11, so the board doesn't depend on which thumbwheel the
    # case takes; RV1 is in the BOM but not on the board.
    rv = (254.0, 76.2)
    s.symbol("Device:R_Potentiometer", "RV1", "100k", rv, on_board=False,
             props={"Note": "off the board: a side thumbwheel 10k-100k, linear, wired to J11 (the case picks it)"},
             ref_at=(rv[0] + 3.81, rv[1] - 1.27), val_at=(rv[0] + 3.81, rv[1] + 1.27))
    j11 = (292.1, 73.66)
    s.symbol("Connector_Generic:Conn_01x03", "J11", "brightness wheel", j11,
             footprint="Connector_JST:JST_SH_SM03B-SRSS-TB_1x03-1MP_P1.00mm_Horizontal",
             props={"Note": "1 the wheel's top (SENSE_EN), 2 its wiper, 3 GND"},
             ref_at=(j11[0] + 2.54, j11[1] - 5.08), val_at=(j11[0] + 2.54, j11[1] + 7.62))
    s.term("Connector_Generic:Conn_01x03", j11, "1", "glabel", "SENSE_EN", length=7.62, shape="input")
    s.term("Connector_Generic:Conn_01x03", j11, "2", "glabel", "WHEEL_ADC", length=7.62, shape="output")
    s.power("power:GND", s.term("Connector_Generic:Conn_01x03", j11, "3", "wire", length=5.08), rot=270)
    s.term("Device:R_Potentiometer", rv, "1", "glabel", "SENSE_EN", shape="input")
    s.term("Device:R_Potentiometer", rv, "3", "gnd")
    s.term("Device:R_Potentiometer", rv, "2", "glabel", "WHEEL_ADC", length=7.62, shape="output")
    two("Device:C", "C61", "100nF", (233.68, 99.06), glab("WHEEL_ADC", "output"), G, FP_C0402,
        {"LCSC": "C1525", "Note": "at the wiper: holds it for the ADC's sample"})

    if with_buzzer:
        s.text("Power: all three are off asleep: the buzzer and motor transistors held off by their pull-downs, the wheel\n"
               "unpowered (SENSE_EN low, 33 uA at most while read). The buzzer and motor run from +3V3 (TPS63802, 2 A).",
               (25.4, 160.02))
    else:
        s.text("Power: both are off asleep: the motor's transistor held off by its pull-down, the wheel unpowered\n"
               "(SENSE_EN low, 33 uA at most while read). The motor runs from +3V3.", (25.4, 160.02))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 11: the module connector

def block11(path, page, pcm=False):
    """pcm: Rev 1's call audio on slot pins 25-28 (docs/expansion.md, user 2026-12-31); Rev 0 leaves them reserved."""
    s = Sheet("11_modules", PROJECT, path, title="Rev 0: the module connector", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 11 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("power", "PWR_FLAG"), ("Device", "R"), ("Device", "C"),
                      ("Device", "D_TVS"), ("Power_Management", "TPS22917DBV"), ("Transistor_FET", "2N7002"),
                      ("Power_Protection", "SRV05-4"), ("Connector_Generic", "Conn_02x20_Odd_Even")):
        s.use(f"{lib}:{name}", stock(lib, name))
    B = "almanac:74LVC125A"
    s.use(B, lvc125())

    def two(lib, ref, value, at, top, bot, fp, props):
        s.symbol(lib, ref, value, at, footprint=fp, props=props,
                 ref_at=(at[0] + 2.54, at[1] - 1.27), val_at=(at[0] + 2.54, at[1] + 1.27))
        for n, t in (("1", top), ("2", bot)):
            s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None, shape=t[2] if len(t) > 2 else "bidirectional")

    G, V3 = ("gnd",), ("3v3",)
    lab = lambda n: ("label", n)  # noqa: E731
    glab = lambda n, shape="bidirectional": ("glabel", n, shape)  # noqa: E731
    VX = glab("EXP_3V3")
    C = lambda ref, v, at, top, bot, note, lcsc="", fp=FP_C0402: two(  # noqa: E731
        "Device:C", ref, v, at, top, bot, fp, {k: x for k, x in (("LCSC", lcsc), ("Note", note)) if x})
    R = lambda ref, v, at, top, bot, note, lcsc="": two(  # noqa: E731
        "Device:R", ref, v, at, top, bot, FP_R0402, {k: x for k, x in (("LCSC", lcsc), ("Note", note)) if x})

    # EXP_3V3: a TPS22917 from +3V3, ON from the TCA8418's COL9 (EXP_PWR_EN), held off by 1M while the
    # TCA8418's pin is still an input. No current limit on Rev 0: the firmware checks the module's stated
    # current (ID EEPROM byte 12) against what is left.
    L = "Power_Management:TPS22917DBV"
    u16 = (50.8, 45.72)
    s.symbol(L, "U16", "TPS22917DBV", u16, footprint="Package_TO_SOT_SMD:SOT-23-6", props={"MPN": "TPS22917DBVR"},
             ref_at=(u16[0] - 2.54, u16[1] - 10.16), val_at=(u16[0] + 5.08, u16[1] - 10.16))
    s.term(L, u16, "1", "3v3", length=5.08)
    s.term(L, u16, "3", "glabel", "EXP_PWR_EN", length=7.62, shape="input")
    s.term(L, u16, "2", "gnd")
    s.term(L, u16, "6", "glabel", "EXP_3V3", length=7.62)
    s.term(L, u16, "5", "label", "EXP_QOD", length=7.62)
    s.term(L, u16, "4", "nc")
    R("R54", "100", (86.36, 45.72), VX, lab("EXP_QOD"), "QOD resistor", lcsc="C25076")
    R("R55", "1M", (25.4, 71.12), glab("EXP_PWR_EN", "input"), G, "off until the TCA8418 drives it", lcsc="C26083")
    C("C62", "1uF", (38.1, 71.12), V3, G, "at VIN", lcsc="C52923")
    C("C63", "10uF", (99.06, 71.12), VX, G, "at the connector", lcsc="C19702", fp=FP_C0603)
    C("C64", "100nF", (111.76, 71.12), VX, G, "at the connector", lcsc="C1525")

    # I2C: two 2N7002 (BSS138 before: 2N7002 is basic, Vgs(th) 2.5 V at most, enough at 3.3 V) between the main bus and the connector, gates on EXP_3V3, sources on the module's side
    # (the body diode then blocks the main bus feeding an unpowered module); 4.7k pull-ups to EXP_3V3 there.
    for k, (q, net, x, rp) in enumerate((("Q7", "I2C_SDA", 152.4, "R56"), ("Q8", "I2C_SCL", 213.36, "R57"))):
        xs = "X_" + net[4:]
        qa = (x, 50.8)
        s.symbol("Transistor_FET:2N7002", q, "2N7002", qa, rot=90, footprint=FP_SOT23,
                 props={"Note": "Vgs(th) under 1.5 V: on at 3.3 V"},
                 ref_at=(qa[0] - 3.81, qa[1] - 8.89), val_at=(qa[0] + 3.81, qa[1] - 8.89))
        s.term("Transistor_FET:2N7002", qa, "3", "glabel", net, rot=90, length=7.62)
        s.term("Transistor_FET:2N7002", qa, "2", "glabel", xs, rot=90, length=7.62)
        s.term("Transistor_FET:2N7002", qa, "1", "glabel", "EXP_3V3", rot=90)
        R(rp, "4.7k", (x + 12.7, 71.12), VX, glab(xs), "pull-up on the module's side", lcsc="C25900")

    # SPI and UART: 74LVC125A buffers powered from EXP_3V3, so with the module off they are high-Z and take no
    # current from the PDA's pins (Ioff). U17 drives the module; U18 drives MISO only while EXP_CS is low (the
    # card shares MISO), and RX and INT always.
    u17 = (279.4, 63.5)
    s.symbol(B, "U17", "74LVC125A", u17, props={"MPN": "74LVC125APW", "Note": "PDA to module"},
             ref_at=(u17[0] - 2.54, u17[1] - 20.32), val_at=(u17[0] + 5.08, u17[1] - 20.32))
    for oe in ("1", "4", "10", "13"):
        s.term(B, u17, oe, "gnd", length=5.08)
    for a, y, src, dst in (("2", "3", "SPI0_SCK", "X_SCK"), ("5", "6", "SPI0_MOSI", "X_MOSI"),
                           ("9", "8", "EXP_CS", "X_CS"), ("12", "11", "EXP_TX", "X_TX")):
        s.term(B, u17, a, "glabel", src, length=10.16, shape="input")
        s.term(B, u17, y, "glabel", dst, length=7.62, shape="output")
    s.term(B, u17, "14", "glabel", "EXP_3V3")
    s.term(B, u17, "7", "gnd")
    C("C65", "100nF", (307.34, 40.64), VX, G, "at U17's VCC", lcsc="C1525")

    u18 = (279.4, 139.7)
    s.symbol(B, "U18", "74LVC125A", u18, props={"MPN": "74LVC125APW", "Note": "module to PDA"},
             ref_at=(u18[0] - 2.54, u18[1] - 20.32), val_at=(u18[0] + 5.08, u18[1] - 20.32))
    s.term(B, u18, "1", "glabel", "EXP_CS", length=10.16, shape="input")
    s.term(B, u18, "4", "gnd", length=5.08)
    s.term(B, u18, "10", "gnd", length=5.08)
    s.term(B, u18, "13", "glabel", "EXP_3V3", length=10.16)
    s.term(B, u18, "12", "gnd", length=5.08)
    s.term(B, u18, "11", "nc")
    for a, y, src, dst in (("2", "3", "X_MISO", "SPI0_MISO"), ("5", "6", "X_RX", "EXP_RX"),
                           ("9", "8", "X_INT", "EXP_INT")):
        s.term(B, u18, a, "glabel", src, length=10.16, shape="input")
        s.term(B, u18, y, "glabel", dst, length=7.62, shape="output")
    s.term(B, u18, "14", "glabel", "EXP_3V3")
    s.term(B, u18, "7", "gnd")
    C("C66", "100nF", (307.34, 116.84), VX, G, "at U18's VCC", lcsc="C1525")
    R("R58", "100k", (203.2, 160.02), glab("X_MISO"), G, "MISO not floating while the module lets go", lcsc="C25741")
    R("R59", "100k", (215.9, 160.02), VX, glab("X_RX"), "UART idle high", lcsc="C25741")
    R("R60", "10k", (228.6, 160.02), VX, glab("X_INT"), "the module's open-drain INT", lcsc="C25744")

    # The connector (user, 2026-12-25): a card-edge cartridge slot at the top of the back; the module's board
    # edge is the plug. Samtec HSEC8-120-01-L-RA, 2 x 20 at 0.8 mm, on the slot board (hardware/slot), which is
    # soldered here by its castellated edge, pin for pin: J9's pads are the socket's pins. Grounds between the
    # groups; 25-38 reserved.
    J = "Connector_Generic:Conn_02x20_Odd_Even"
    j9 = (88.9, 139.7)
    s.symbol(J, "J9", "module slot", j9, footprint="almanac:SlotBoard_Land_40",
             props={"Note": "the slot board (hardware/slot: HSEC8-120-01-L-RA on 1.0 mm, castellated) soldered "
                            "here; pin order in docs/expansion.md"},
             ref_at=(j9[0] + 1.27, j9[1] - 27.94), val_at=(j9[0] + 1.27, j9[1] + 27.94))
    pins = {"1": "GND", "2": "GND", "3": "VBAT", "4": "VBAT", "5": "EXP_3V3", "6": "EXP_3V3", "7": "GND",
            "8": "GND", "9": "X_SDA", "10": "X_SCL", "11": "X_INT", "12": "X_DET", "13": "GND", "14": "GND",
            "15": "X_TX", "16": "X_RX", "17": None, "18": "X_CS", "19": "GND", "20": "GND", "21": "X_SCK",
            "22": "X_MOSI", "23": "X_MISO", "24": "GND",
            **{str(n): None for n in range(25, 39)}, "39": "GND", "40": "GND"}
    if pcm:
        pins.update({"25": "X_PCM_CLK", "26": "X_PCM_SYNC", "27": "X_PCM_IN", "28": "X_PCM_OUT"})
    for num, net in pins.items():
        if net is None:
            s.term(J, j9, num, "nc")  # 17 EXP_GPIO (not wired on Rev 0); 25-38 reserved
        elif net == "GND":  # sideways, clear of the next row
            s.power("power:GND", s.term(J, j9, num, "wire", length=5.08), rot=270 if int(num) % 2 else 90)
        elif net == "VBAT":
            s.term(J, j9, num, "glabel", "VBAT", length=10.16)
        else:
            s.term(J, j9, num, "glabel", net, length=10.16)

    # DET: to the TCA8418's ROW5 (pulled up there) through 1k; a module grounds it.
    R("R61", "1k", (139.7, 177.8), glab("X_DET"), glab("EXP_DET", "output"), "limits an ESD pulse into the TCA8418",
      lcsc="C11702")

    # ESD at the connector: two SRV05-4 on the module's lines (VP on EXP_3V3: every one of these is in the
    # module's domain or behind a powered-down buffer, so nothing feeds EXP_3V3 through them), single TVS diodes
    # on MISO, DET (pulled up from +3V3: kept off EXP_3V3's clamp) and VBAT.
    S4 = "Power_Protection:SRV05-4"
    for ref, at, lines in (("D24", (165.1, 215.9), ("X_SDA", "X_SCL", "X_INT", "X_TX")),
                           ("D25", (243.84, 215.9), ("X_RX", "X_CS", "X_SCK", "X_MOSI"))):
        s.symbol(S4, ref, "SRV05-4", at, footprint="Package_TO_SOT_SMD:SOT-23-6", props={"MPN": "SRV05-4"},
                 ref_at=(at[0], at[1] - 10.16), val_at=(at[0], at[1] + 10.16))
        for num, net in zip(("1", "3", "4", "6"), lines):
            s.term(S4, at, num, "glabel", net, length=5.08)
        s.term(S4, at, "5", "glabel", "EXP_3V3")
        s.term(S4, at, "2", "gnd")
    for i, (ref, net) in enumerate((("D26", "X_MISO"), ("D27", "X_DET"), ("D28", "VBAT"))):
        at = (50.8 + 22.86 * i, 213.36)
        s.symbol("Device:D_TVS", ref, "H5VLD3B", at, rot=270, footprint="Diode_SMD:D_SOD-323",
                 props={"Note": "bidirectional, 5 V"},
                 ref_at=(at[0] + 2.54, at[1] - 1.27), val_at=(at[0] + 2.54, at[1] + 1.27))
        s.term("Device:D_TVS", at, "1", "glabel", net, rot=270)
        s.term("Device:D_TVS", at, "2", "gnd", rot=270)

    if pcm:
        # Call audio (Rev 1, user 2026-12-31): PCM on pins 25-28, the module always the clock's master (a modem's
        # PCM usually is). U105, a third 74LVC125A on EXP_3V3 like U17/U18: three gates bring CLK, SYNC and the
        # module's data in, one sends ours out; with the module off every line is high-Z (Ioff). Pull-downs on the
        # module's side keep the inputs still while a module without PCM (pins unconnected) is in.
        u104 = (355.6, 63.5)
        s.symbol(B, "U105", "74LVC125A", u104, props={"MPN": "74LVC125APW", "Note": "call audio (PCM)"},
                 ref_at=(u104[0] - 2.54, u104[1] - 20.32), val_at=(u104[0] + 5.08, u104[1] - 20.32))
        for oe in ("1", "4", "10", "13"):
            s.term(B, u104, oe, "gnd", length=5.08)
        for a, y, src, dst in (("2", "3", "X_PCM_CLK", "PCM_CLK"), ("5", "6", "X_PCM_SYNC", "PCM_SYNC"),
                               ("9", "8", "X_PCM_IN", "PCM_IN"), ("12", "11", "PCM_OUT", "X_PCM_OUT")):
            s.term(B, u104, a, "glabel", src, length=10.16, shape="input")
            s.term(B, u104, y, "glabel", dst, length=7.62, shape="output")
        s.term(B, u104, "14", "glabel", "EXP_3V3")
        s.term(B, u104, "7", "gnd")
        C("C144", "100nF", (383.54, 40.64), VX, G, "at U105's VCC", lcsc="C1525")
        for i, (ref, net) in enumerate((("R107", "X_PCM_CLK"), ("R108", "X_PCM_SYNC"), ("R109", "X_PCM_IN"))):
            R(ref, "100k", (345.44 + 12.7 * i, 106.68), glab(net), G, "still while a module without PCM is in",
              lcsc="C25741")
        at = (363.22, 160.02)
        s.symbol(S4, "D105", "SRV05-4", at, footprint="Package_TO_SOT_SMD:SOT-23-6", props={"MPN": "SRV05-4"},
                 ref_at=(at[0], at[1] - 10.16), val_at=(at[0], at[1] + 10.16))
        for num, net in zip(("1", "3", "4", "6"), ("X_PCM_CLK", "X_PCM_SYNC", "X_PCM_IN", "X_PCM_OUT")):
            s.term(S4, at, num, "glabel", net, length=5.08)
        s.term(S4, at, "5", "glabel", "EXP_3V3")
        s.term(S4, at, "2", "gnd")

    s.text("Power: EXP_3V3 is off (discharged) unless a module is in and its app needs it; then the buffers and the\n"
           "I2C switches isolate the module's lines (CLAUDE.md §3 rule 5): an unpowered module takes nothing from the\n"
           "PDA's buses, and the card can use spi0 with the module off. VBAT is the battery's, unswitched (docs/expansion.md).\n"
           "EXP_GPIO (pin 17) is not wired on Rev 0; " + ("29-38 are reserved." if pcm else "25-38 are reserved."),
           (25.4, 241.3))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 12: Qi

def block12(path, page):
    s = Sheet("12_qi", PROJECT, path, title="Rev 0: Qi wireless charging", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 12 of 12 (hardware/rev0/README.md)", "Draft: not reviewed, not ordered"]
    for lib, name in (("power", "GND"), ("Device", "R"), ("Device", "C"), ("Device", "D_TVS"),
                      ("Connector_Generic", "Conn_01x02"), ("Connector", "TestPoint")):
        s.use(f"{lib}:{name}", stock(lib, name))

    def two(lib, ref, value, at, top, bot, fp, props):
        s.symbol(lib, ref, value, at, footprint=fp, props=props,
                 ref_at=(at[0] + 2.54, at[1] - 1.27), val_at=(at[0] + 2.54, at[1] + 1.27))
        for n, t in (("1", top), ("2", bot)):
            s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None, shape=t[2] if len(t) > 2 else "bidirectional")

    G = ("gnd",)
    glab = lambda n, shape="bidirectional": ("glabel", n, shape)  # noqa: E731
    lab = lambda n: ("label", n)  # noqa: E731

    # A ready-made Qi receiver module (coil + receiver, 5 V out, about 1 A) on J10: the receiver chip for the final
    # board is still open (CLAUDE.md §8 item 3); this board tests the charging path, the coil's place over the
    # battery and NFC beside it. Its 5 V joins USB at the charger's input through D2 (block 2).
    j10 = (50.8, 76.2)
    s.symbol("Connector_Generic:Conn_01x02", "J10", "Qi receiver", j10,
             footprint="Connector_JST:JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal",
             props={"Note": "a 5 V Qi receiver module, coil centred over the battery (decisions 2026-11-26)"},
             ref_at=(j10[0] - 2.54, j10[1] - 5.08), val_at=(j10[0] - 2.54, j10[1] + 7.62))
    s.term("Connector_Generic:Conn_01x02", j10, "1", "label", "QI_IN", length=7.62)
    s.power("power:GND", s.term("Connector_Generic:Conn_01x02", j10, "2", "wire", length=5.08), rot=270)

    # The module's output to QI_5V through a 0 ohm link (cut it to test without Qi), a TVS (6 V stand-off: the
    # module may sit at 5.5 V) and 10 uF.
    two("Device:R", "R62", "0", (101.6, 63.5), lab("QI_IN"), glab("QI_5V", "output"), "Resistor_SMD:R_0805_2012Metric",
        {"LCSC": "C17477", "Note": "link: remove to run without Qi"})
    d29 = (88.9, 93.98)
    s.symbol("Device:D_TVS", "D29", "SMF6.0CA", d29, rot=270, footprint="Diode_SMD:D_SOD-123F",
             props={"Note": "6 V stand-off, bidirectional"}, ref_at=(d29[0] + 2.54, d29[1] - 1.27),
             val_at=(d29[0] + 2.54, d29[1] + 1.27))
    s.term("Device:D_TVS", d29, "1", "label", "QI_IN", rot=270)
    s.term("Device:D_TVS", d29, "2", "gnd", rot=270)
    two("Device:C", "C67", "10uF", (76.2, 93.98), lab("QI_IN"), G, FP_C0805, {"LCSC": "C15850", "Note": "10 V+"})

    # "Power present" for the firmware: 68k / 100k from QI_5V to the TCA8418's COL5 (3.0 V at 5 V, over its
    # 0.7 x VCC threshold down to 3.9 V in; 30 uA only while on a pad).
    for ref, v, at, props in (("R63", "68k", (139.7, 76.2), {"LCSC": "C36871", "Note": "status divider"}),
                              ("R64", "100k", (139.7, 96.52), {"LCSC": "C25741"})):
        s.symbol("Device:R", ref, v, at, footprint=FP_R0402, props=props,
                 ref_at=(at[0] + 2.54, at[1] - 1.27), val_at=(at[0] + 2.54, at[1] + 1.27))
    s.term("Device:R", (139.7, 76.2), "1", "glabel", "QI_5V", shape="input")
    s.term("Device:R", (139.7, 96.52), "2", "gnd")
    mid = (139.7, 86.36)
    s.wire(s.pin_at("Device:R", (139.7, 76.2), "2"), mid)
    s.wire(mid, s.pin_at("Device:R", (139.7, 96.52), "1"))
    s.wire(mid, (152.4, 86.36))
    s.junction(mid)
    s.glabel("QI_STAT", (152.4, 86.36), shape="output")
    s.symbol("Connector:TestPoint", "TP13", "QI_5V", (177.8, 71.12), footprint=FP_TP, in_bom=False,
             ref_at=(180.34, 68.58), val_at=(180.34, 66.04), hide_val=True)
    s.glabel("QI_5V", (177.8, 71.12), rot=270)

    s.text("NFC while on a pad: the firmware turns NFC listening and Wake on NFC tap off when QI_STAT is high\n"
           "(decisions 2026-11-26). Asleep: nothing here draws unless the device is on a pad.", (25.4, 134.62))
    return s


def bq_fp():
    return "Package_DFN_QFN:Texas_DLH0010A_WSON-10-1EP_2.2x2mm_P0.4mm_EP0.9x1.5mm"


# ---------------------------------------------------------------------------------------------------

BLOCKS = [
    ("01 Module and skeleton", "sheets/01_module.kicad_sch", block1),
    ("02 Power", "sheets/02_power.kicad_sch", block2),
    ("03 Display", "sheets/03_display.kicad_sch", block3),
    ("04 Clock", "sheets/04_clock.kicad_sch", block4),
    ("05 Touch", "sheets/05_touch.kicad_sch", block5),
    ("06 Buttons", "sheets/06_buttons.kicad_sch", block6),
    ("07 Card", "sheets/07_card.kicad_sch", block7),
    ("08 NFC", "sheets/08_nfc.kicad_sch", block8),
    ("09 Infrared", "sheets/09_infrared.kicad_sch", block9),
    ("10 Sound", "sheets/10_sound.kicad_sch", block10),
    ("11 Modules", "sheets/11_modules.kicad_sch", block11),
    ("12 Qi", "sheets/12_qi.kicad_sch", block12),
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
