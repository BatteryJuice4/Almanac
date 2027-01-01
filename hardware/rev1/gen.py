#!/usr/bin/env python3
"""gen.py: the Rev 1 schematic, step 1: the blocks that don't depend on the processor (hardware/rev1/README.md).

    python3 hardware/rev1/gen.py          # writes lib/, rev1.kicad_sch and sheets/*.kicad_sch
    kicad-cli sch erc hardware/rev1/rev1.kicad_sch

Blocks that are the same as Rev 0's are built by Rev 0's own functions (hardware/rev0/gen.py), so a fix there
reaches both boards. Rev 1's new and changed blocks are here. Sheet 1 is the processor's place: until the chip is
chosen it holds a stand-in symbol (not on the board, not in the BOM) with one pin per signal the other sheets
send to the processor, made from the sheets themselves, and the I2C pull-ups.

Reference numbers: Rev 0's blocks keep theirs; parts new on Rev 1 start at 100 (R100, C100, U100, ...).
"""

import importlib.util
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REV0 = os.path.join(HERE, "..", "rev0")
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
from kisch import Sheet, make_ic, stock, uid  # noqa: E402
import kisch  # noqa: E402

_spec = importlib.util.spec_from_file_location("rev0_gen", os.path.join(REV0, "gen.py"))
r0 = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(r0)

PROJECT = "rev1"
DATE = "2026-12-28"
ROOT_UUID = uid(PROJECT, "root")
r0.PROJECT, r0.DATE = PROJECT, DATE  # Rev 0's block functions read these when they build a sheet

FP_R0402, FP_C0402, FP_C0603, FP_C0805 = r0.FP_R0402, r0.FP_C0402, r0.FP_C0603, r0.FP_C0805
FP_TP, FP_SOT23 = r0.FP_TP, r0.FP_SOT23
DRAFT = "Rev 1 step 1: draft, not reviewed, not ordered"

# Sourcing of Rev 1's own parts (LCSC numbers looked up 2026-12-28; B basic, P preferred, E extended).
_SOURCING = {
    "J100": {"LCSC": "C165948", "MPN": "TYPE-C-31-M-12"},  # E, HRO 16-pin USB 2.0 receptacle
    "D100": {"LCSC": "C85364", "MPN": "SRV05-4-P-T7"},  # P, the same part as Rev 0's slot ESD: no new kind
    ("R100", "R101"): {"LCSC": "C25905"},  # 5.1k 0402
    "R102": {"LCSC": "C25792"},  # 47k 0402, B
    "U5": {"LCSC": "C2072359", "MPN": "TPS610997YFFR"},  # E, the fixed 5.0 V boost (DSBGA-6 only)
    # Sheet 13, sound (looked up 2026-12-28)
    # E, the codec that records too (user 2026-12-31: a microphone on Rev 1); the DAC3101 (C2651664) before it
    "U101": {"LCSC": "C544363", "MPN": "TLV320AIC3110IRHBR"},
    # E, TDK T3902 PDM microphone, bottom port (DS-000357); the Linkeeper ones at LCSC have no datasheet to read
    "U104": {"LCSC": "C3171752", "MPN": "MMICT390200012"},
    "C145": {"LCSC": "C52923"},  # 1 uF 0402, B: the headset mic into MIC1LM
    "C146": {"LCSC": "C1525"},  # 100 nF 0402, B: at the microphone's VDD
    "U105": {"LCSC": "C6059", "MPN": "74LVC125APW,118"},  # as Rev 0's U17/U18: no new kind (call audio)
    ("R107", "R108", "R109"): {"LCSC": "C25741"},  # 100k, B
    "D105": {"LCSC": "C85364", "MPN": "SRV05-4-P-T7"},  # P, as D100
    "U102": {"LCSC": "C2681320", "MPN": "TPS22917DBVR"},  # E, Rev 0's load switch: no new kind
    "U103": {"LCSC": "C882824", "MPN": "TLV73318PDBVR"},  # E, 1.8 V for DVDD
    "J101": {"LCSC": "C95562", "MPN": "PJ-320D-4A"},  # E, 3.5 mm 4-pole jack, SMD
    # E, Molex PicoBlade 1.25 mm: the speakers (LCSC C49247025) come with a 1.25 mm 2-pin plug on 120 mm leads
    ("J102", "J103"): {"LCSC": "C177225", "MPN": "53261-0271"},
    ("FB100", "FB101", "FB103"): {"LCSC": "C77668", "MPN": "BLM18BD252SN1D"},  # E, 2.5k at 100 MHz (AN383)
    "L100": {"LCSC": "C162661", "MPN": "LQW2BASR27J00L"},  # E, LMATCH 270 nH wire-wound, 1 ohm (AN383)
    ("D101", "D102", "D103"): {"LCSC": "C314264", "MPN": "PESD5V0S1BBN"},  # E, bidirectional, 8 pF
    "D104": {"LCSC": "C316041", "MPN": "ESD9L5.0ST5G"},  # E, 0.6 pF on the antenna conductor (AN383: < 1 pF)
    # Sheet 14, radio (looked up 2026-12-28; the Si4735 is not stocked: the Si4732, user 2026-12-28)
    "U120": {"LCSC": "C2155558", "MPN": "SI4732-A10-GSR"},  # E
    "U121": {"LCSC": "C2681320", "MPN": "TPS22917DBVR"},  # E, the same switch as the codec's
    ("Q120", "Q121"): {"LCSC": "C7420339", "MPN": "BSS138"},  # P
    "Y120": {"LCSC": "C32346", "MPN": "Q13FC13500004"},  # B, FC-135 32.768 kHz 12.5 pF 20 ppm
    ("C124", "C125"): {"LCSC": "C1549"},  # 18 pF C0G 0402, B
    "C126": {"LCSC": "C1546"},  # 100 pF C0G 0402, B
    "C127": {"LCSC": "C1543"},  # 470 nF 0402, B
    "C123": {"LCSC": "C1532"},  # 22 nF 0402, B
    "C122": {"LCSC": "C1525"},  # 100 nF 0402, B
    ("C120", "C121"): {"LCSC": "C52923"},  # 1 uF 0402, B
    "R120": {"LCSC": "C26083"},  # 1M, B
    "R121": {"LCSC": "C25076"},  # 100 ohm, B
    "R122": {"LCSC": "C25741"},  # 100k, B
    ("R123", "R124"): {"LCSC": "C25744"},  # 10k, B
    "J120": {"LCSC": "C160402", "MPN": "SM02B-SRSS-TB(LF)(SN)"},  # E, the AM loopstick's plug (its leads crimped)
    # Sheet 12, Qi (looked up 2026-12-28)
    "U130": {"LCSC": "C45632607", "MPN": "BQ51013CRHLR"},  # E: LCSC has the Q1 grade (BQ51013CQWRHLRQ1, same RHL), 137
    # J121 and J7: gold pads, no part: the battery door's coil tab presses spring pins on them (user 2026-12-28)
    "J121": {"Note": "two gold pads on the back, pad 1 on the left seen from the front: the coil tab's J1 "
                     "(hardware/coiltab) presses on them"},
    ("C130", "C131"): {"LCSC": "C15195"},  # 10 nF 50 V 0402, B (BOOT)
    ("C132", "C133"): {"LCSC": "C1532"},  # 22 nF 50 V 0402, B (COMM)
    ("C134", "C135"): {"LCSC": "C1623"},  # 470 nF 25 V 0603, B (CLAMP)
    "C136": {"LCSC": "C5451690", "MPN": "C1206N473J050T"},  # E, 47 nF 50 V C0G 1206 (series resonant)
    "C137": {"LCSC": "C119053", "MPN": "GRM3195C1H393JA01D"},  # E, 39 nF 50 V C0G 1206 (series resonant)
    "C139": {"LCSC": "C76947", "MPN": "GRM1555C1H102JA01D"},  # E, 1 nF 50 V C0G 0402 (parallel resonant)
    ("C140", "C141", "C143"): {"LCSC": "C15850"},  # 10 uF 25 V 0805, B
    "C142": {"LCSC": "C1591"},  # 100 nF 50 V 0603
    "R130": {"LCSC": "C25765"},  # 20k, B (ROS)
    ("R131", "R133"): {"LCSC": "C17168"},  # 0 ohm, B (the calibration's second resistor)
    "R132": {"LCSC": "C25087"},  # 200 ohm 1%, B (RFOD)
    "R134": {"LCSC": "C25104"},  # 330 ohm 1%, B (R1)
    "R135": {"LCSC": "C36871"},  # 68k, P (status divider, as Rev 0)
    "R136": {"LCSC": "C25741"},  # 100k, B
    "R137": {"LCSC": "C25744"},  # 10k, B (TS without an NTC)
    ("C100", "C101"): {"LCSC": "C15008"},  # 100 uF 6.3 V 1206, B
    ("C102", "C103"): {"LCSC": "C45783"},  # 22 uF 0805, B
    ("C104", "C105", "C106", "C107"): {"LCSC": "C19702"},  # 10 uF 0603, B
    ("C108", "C109", "C110", "C111", "C112", "C113"): {"LCSC": "C1525"},  # 100 nF 0402, B
    ("C114", "C115", "C116", "C117", "C118", "C119"): {"LCSC": "C52923"},  # 1 uF 0402, B
    "R103": {"LCSC": "C25741"},  # 100k 0402, B
    "R104": {"LCSC": "C25879"},  # 2.2k 0402, B
    "R105": {"LCSC": "C26083"},  # 1M 0402, B
    "R106": {"LCSC": "C25076"},  # 100 ohm 0402, B
    # Sheet 8: the NFC loop's leads on the door's tab too (user 2026-12-28)
    "J7": {"_footprint": "almanac:ContactPads_1x02_P2.54mm", "_in_bom": False, "LCSC": "", "MPN": "",
           "Note": "two gold pads on the back, pad 1 on the left seen from the front: the coil tab's J2 presses on them "
                   "(hardware/coiltab)"},
    # Sheet 9: the receiver in the SMD side-view TSOP75238 (the TSOP38238 is 8.3 mm tall, the space 5.2), same family
    "U14": {"_footprint": "almanac:Vishay_TSOP75_SideView", "_value": "TSOP75238TR", "LCSC": "C511498",
            "MPN": "TSOP75238TR", "Note": "side view (taping TR), lens at the top edge; 3.0 mm tall"},  # E
    # Sheet 10: the thumbwheel on the board (Alps RK10J, 14 mm knob, through the left side), not on a plug
    "RV1": {"_footprint": "almanac:Alps_RK10J_Reflow", "_on_board": True, "_value": "10k", "LCSC": "C470766",
            "MPN": "RK10J11R0A0H", "Note": "on the back, knob 1 mm out of the left side (rev1/mech.py WHEEL); "
            "10k: 0.33 mA only while read"},  # E
    "J11": {"_on_board": False, "_in_bom": False, "LCSC": "", "MPN": "", "Note": "not on Rev 1: RV1 is on the board"},
}
# The final board is assembled whole (CLAUDE.md §8 item 4): no part is left to fit by hand, as Rev 0 did.
for _v in kisch.PARTS.values():
    _v.pop("Fit", None)
for _k, _v in _SOURCING.items():
    for _r in (_k if isinstance(_k, tuple) else (_k,)):
        kisch.PARTS[_r] = _v

# Signals that join blocks to each other, not to the processor: kept off the stand-in's pins.
NOT_PROCESSOR = {"VSYS", "VBAT", "VBUS", "QI_5V", "+5V_LCD", "RTC_CLKOUT", "EXP_3V3", "LCD_EXTCOMIN",
                 "FM_ANT", "RADIO_L", "RADIO_R"}  # FM_ANT and RADIO_L/R join sheets 13 and 14
NOT_PROCESSOR_RE = re.compile(r"^X_")  # the slot's own side of the module lines (block 11)


def rev1(sheet, block, note, keep_text=False):
    """A sheet built by Rev 0's function, retitled for Rev 1, with Rev 1's note in place of Rev 0's."""
    sheet.title = sheet.title.replace("Rev 0", "Rev 1")
    sheet.comments = [f"Block {block} (hardware/rev1/README.md); circuit from Rev 0's sheet {block}", DRAFT]
    if not keep_text:
        sheet.items = [i for i in sheet.items if not i.startswith("(text ")]
    sheet.text(note, (25.4, 254.0))
    return sheet


def two(s, lib, ref, value, at, top, bot, fp, props=None, rot=0, length=2.54):
    """A two-pin part placed upright, pin 1 at the top: top/bot are term() arguments."""
    dx = 2.54 if rot == 0 else 3.81
    s.symbol(lib, ref, value, at, rot=rot, footprint=fp, props=props or {},
             ref_at=(at[0] + dx, at[1] - 1.27), val_at=(at[0] + dx, at[1] + 1.27))
    n1, n2 = ("1", "2") if rot == 0 else ("2", "1")
    for n, t in ((n1, top), (n2, bot)):
        s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None, rot=rot, length=length,
               shape=t[2] if len(t) > 2 else "bidirectional")


G, V3 = ("gnd",), ("3v3",)
lab = lambda n: ("label", n)  # noqa: E731
glab = lambda n, shape="bidirectional": ("glabel", n, shape)  # noqa: E731


# ---------------------------------------------------------------------------------------------------
# Block 1: the processor's place (a stand-in until the chip is chosen)

def processor_standin(signals):
    half = (len(signals) + 1) // 2
    left = [(str(i + 1), n, "bidirectional") for i, n in enumerate(signals[:half])]
    right = [(str(half + i + 1), n, "bidirectional") for i, n in enumerate(signals[half:])]
    n = len(signals)
    return make_ic(
        "PROCESSOR_TBD", "U", "", "", "Stand-in for Rev 1's processor block (chip, flash, PSRAM, crystal, radio): "
        "not a part. One pin per signal the other sheets need from it.",
        left=left, right=right, top=[(str(n + 1), "3V3", "power_in")], bottom=[(str(n + 2), "GND", "power_in")],
        width=50.8, keywords="placeholder")


def block1(path, page, signals):
    s = Sheet("01_processor", PROJECT, path, title="Rev 1: the processor (to be chosen)", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 1 (hardware/rev1/README.md): drawn once the final chip is chosen", DRAFT]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("power", "PWR_FLAG"), ("Device", "R")):
        s.use(f"{lib}:{name}", stock(lib, name))
    # ground's power flag: the battery, through passive parts, is its source (+3V3 is driven by block 2)
    s.power("power:GND", (101.6, 88.9))
    s.power("power:PWR_FLAG", (101.6, 88.9), rot=180)
    P = "almanac:PROCESSOR_TBD"
    pins = s.use(P, processor_standin(signals))
    at = (190.5, 139.7)
    s.symbol(P, "U100", "processor (to be chosen)", at, in_bom=False, on_board=False,
             props={"Note": "a stand-in, not a part: replaced by the processor block"},
             ref_at=(at[0], at[1] - 3.81 - 2.54 * ((len(signals) + 1) // 2) / 2 - 10), val_at=(at[0], at[1] + 2))
    for num, (px, py, typ, ang) in pins.items():
        if num == str(len(signals) + 1):
            s.term(P, at, num, "3v3")
        elif num == str(len(signals) + 2):
            s.term(P, at, num, "gnd")
        else:
            s.term(P, at, num, "glabel", signals[int(num) - 1], length=7.62)
    # The shared I2C bus's pull-ups (Rev 0 had them on its module sheet): 4.7k to 3V3, for 400 kHz with every
    # part on the bus (touch, RTC, charger status, codec, radio, slot switch).
    for ref, net, x in (("R2", "I2C_SDA", 63.5), ("R3", "I2C_SCL", 76.2)):
        two(s, "Device:R", ref, "4.7k", (x, 76.2), V3, glab(net), FP_R0402, {"LCSC": "C25900"})
    s.text("Rev 1's processor block goes here once the final chip is chosen (ESP32-S31 provisionally, confirmed\n"
           "after a development board runs the OS's port; else the RP2350B plan). Until then U100 stands in for it:\n"
           "not a part, not on the board, not in the BOM. Its pins are every signal the other sheets send to the\n"
           "processor, collected by gen.py from their global labels, so this sheet keeps up with them by itself.\n"
           "The pin map (firmware/devices/rev1/pins.h) is chosen with the chip.", (25.4, 254.0))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 2: power. Rev 0's, with USB-C on the board and no output expander: every enable comes from the processor.

# The bring-up row's pads in order (net, how its pin ends): pad 1 first
TEST_ROW = [("GND", "gnd"), ("+3V3", "3v3"), ("VSYS", "glabel"), ("VBAT", "glabel"), ("VBUS", "glabel"),
            ("+5V_LCD", "glabel"), ("I2C_SDA", "glabel"), ("I2C_SCL", "glabel"), ("DEBUG_TX", "glabel"),
            ("DEBUG_RX", "glabel"), ("GND", "gnd")]


def block2(path, page):
    s = Sheet("02_power", PROJECT, path, title="Rev 1: power and USB-C", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 2 (hardware/rev1/README.md); Rev 0's sheet 2 with USB-C on the board", DRAFT]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("power", "PWR_FLAG"), ("Device", "R"),
                      ("Device", "C"), ("Device", "L"), ("Device", "D_Schottky"), ("Device", "D_TVS"),
                      ("Device", "Thermistor_NTC"), ("Connector_Generic", "Conn_01x02"),
                      ("Transistor_FET", "2N7002"), ("Transistor_FET", "AO3401A"),
                      ("Connector", "USB_C_Receptacle_USB2.0_16P"), ("Power_Protection", "SRV05-4"),
                      ("Connector", "TestPoint")):
        s.use(f"{lib}:{name}", stock(lib, name))
    s.use("almanac:BQ25185", r0.bq25185())
    s.use("almanac:TPS63802", r0.tps63802())
    R = lambda ref, v, at, top, bot, lcsc="", note="", fp=FP_R0402: two(  # noqa: E731
        s, "Device:R", ref, v, at, top, bot, fp, {k: x for k, x in (("LCSC", lcsc), ("Note", note)) if x})
    C = lambda ref, v, at, top, bot, lcsc="", note="", fp=FP_C0402: two(  # noqa: E731
        s, "Device:C", ref, v, at, top, bot, fp, {k: x for k, x in (("LCSC", lcsc), ("Note", note)) if x})

    # --- USB-C, device only (charging and sync), centred on the bottom edge. CC1/CC2 5.1k to ground: a sink, so
    # a C-to-C cable gives 5 V (USB Type-C spec 4.5.1.3.2). ESD: an SRV05-4 on D+, D- and VBUS (its VCC pin).
    U = "Connector:USB_C_Receptacle_USB2.0_16P"
    j = (40.64, 160.02)
    s.symbol(U, "J100", "USB-C", j, footprint="Connector_USB:USB_C_Receptacle_HRO_TYPE-C-31-M-12",
             props={"Note": "centred on the bottom edge (user, 2026-12-25); device only (decisions 2026-12-16)"},
             ref_at=(j[0] - 7.62, j[1] - 26.67), val_at=(j[0] + 2.54, j[1] - 26.67))
    s.term(U, j, "A4", "glabel", "VBUS", length=7.62)
    s.term(U, j, "A5", "label", "CC1", length=5.08)
    s.term(U, j, "B5", "label", "CC2", length=5.08)
    for num, net in (("A6", "USB_DP"), ("B6", "USB_DP"), ("A7", "USB_DM"), ("B7", "USB_DM")):
        s.term(U, j, num, "glabel", net, length=7.62)
    s.term(U, j, "A8", "nc")
    s.term(U, j, "B8", "nc")
    s.term(U, j, "A1", "gnd")
    s.term(U, j, "SH", "gnd")
    R("R100", "5.1k", (73.66, 190.5), lab("CC1"), G, note="1%: a sink's Rd")
    R("R101", "5.1k", (83.82, 190.5), lab("CC2"), G, note="1%: a sink's Rd")
    S4 = "Power_Protection:SRV05-4"
    d = (114.3, 160.02)
    s.symbol(S4, "D100", "SRV05-4", d, footprint="Package_TO_SOT_SMD:SOT-23-6", props={"MPN": "SRV05-4"},
             ref_at=(d[0], d[1] - 10.16), val_at=(d[0], d[1] + 10.16))
    s.term(S4, d, "1", "glabel", "USB_DP", length=5.08)
    s.term(S4, d, "3", "glabel", "USB_DM", length=5.08)
    s.term(S4, d, "4", "nc")
    s.term(S4, d, "6", "nc")
    s.term(S4, d, "5", "glabel", "VBUS")
    s.term(S4, d, "2", "gnd")

    # --- Inputs: USB VBUS and the Qi receiver (block 12), each through a Schottky diode, so neither feeds the
    # other (and Qi never feeds a computer's USB port).
    for ref, net, y in (("D1", "VBUS", 50.8), ("D2", "QI_5V", 68.58)):
        dd = (46.99, y)
        s.symbol("Device:D_Schottky", ref, "B5819W", dd, rot=180, footprint="Diode_SMD:D_SOD-123",
                 props={"LCSC": "C8598", "Note": "1 A 40 V; about 0.4 V at 0.4 A"},
                 ref_at=(dd[0] - 2.54, dd[1] - 2.54), val_at=(dd[0] - 2.54, dd[1] + 3.81))
        s.term("Device:D_Schottky", dd, "2", "glabel", net, rot=180, length=7.62,
               shape="input" if net == "QI_5V" else "bidirectional")
        e = s.term("Device:D_Schottky", dd, "1", "label", "VCHG_IN", rot=180, length=5.08)
        if ref == "D1":
            s.wire(e, (e[0], e[1] + 5.08))
            s.power("power:PWR_FLAG", (e[0], e[1] + 5.08), rot=180)
    e = (25.4, 38.1)  # VBUS's source is the connector (a passive pin)
    s.glabel("VBUS", e, 0)
    s.power("power:PWR_FLAG", e)
    # USB present: VBUS through 100k/150k (3.0 V at 5 V) to a processor input.
    R("R4", "100k", (33.02, 97.79), glab("VBUS"), glab("VBUS_DET", "output"), lcsc="C25741")
    R("R5", "150k", (48.26, 97.79), glab("VBUS_DET", "output"), G, note="1%")

    # --- The charger (SLUSF65B section 7.2): as Rev 0.
    u2 = (142.24, 63.5)
    B = "almanac:BQ25185"
    s.symbol(B, "U2", "BQ25185", u2, footprint=r0.bq_fp(), props={"MPN": "BQ25185DLHR"},
             ref_at=(u2[0] - 13.97, u2[1] - 10.16), val_at=(u2[0] + 2.54, u2[1] - 10.16))
    for num, kind, net, shape in (("10", "label", "VCHG_IN", None), ("4", "gnd", None, None),
                                  ("7", "label", "ILIM", None), ("8", "label", "ISET", None),
                                  ("1", "glabel", "VSYS", "output"), ("2", "glabel", "VBAT", None),
                                  ("9", "glabel", "CHG_STAT1", "output"), ("3", "glabel", "CHG_STAT2", "output"),
                                  ("6", "label", "TS", None), ("5", "gnd", None, None), ("11", "gnd", None, None)):
        s.term(B, u2, num, kind, net, shape=shape or "bidirectional")
    C("C3", "1uF", (93.98, 87.63), lab("VCHG_IN"), G, note="25 V, X5R, at IN", fp=FP_C0603)
    R("R6", "18k", (104.14, 87.63), lab("ILIM"), G, note="1%: 4.2 V, ILIM500 (Table 6-1)")
    R("R7", "1k", (114.3, 87.63), lab("ISET"), G, note="1%: 300 mA (eq. 1)")
    s.symbol("Device:Thermistor_NTC", "RT1", "10k B3435", (124.46, 87.63), footprint=FP_R0402,
             props={"MPN": "NCP15XH103F03RC", "Note": "against the battery (SLUSF65B 6.3.9); Murata marks it not "
                    "for new designs: choose its successor before ordering Rev 1"})
    s.term("Device:Thermistor_NTC", (124.46, 87.63), "1", "label", "TS")
    s.term("Device:Thermistor_NTC", (124.46, 87.63), "2", "gnd")
    C("C4", "10uF", (167.64, 87.63), glab("VSYS"), G, note="25 V, X5R, at SYS", fp=r0.FP_C0805)
    C("C5", "4.7uF", (180.34, 87.63), glab("VBAT"), G, note="10 V, at BAT", fp=FP_C0603)

    # --- 3.3 V: TPS63802 (SLVSEU9D section 10.2), as Rev 0; lay out as TI's example (hardware/rev1/README.md).
    u3 = (241.3, 63.5)
    T = "almanac:TPS63802"
    s.symbol(T, "U3", "TPS63802", u3, props={"MPN": "TPS63802DLAR"},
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
    two(s, "Device:L", "L1", "0.47uH", (276.86, 60.96), lab("SW1"), lab("SW2"), "Inductor_SMD:L_Murata_DFE201610P",
        {"MPN": "DFE201612E-R47M", "Note": "Table 10-2: 0.47 uH, 5.5 A sat."})
    R("R8", "220k", (302.26, 60.96), V3, lab("FB_HI"), note="1%, with R65: 420k (Table 10-5: 3.3 V)")
    R("R65", "200k", (289.56, 60.96), lab("FB_HI"), lab("FB"), note="1%, in series with R8")
    R("R9", "75k", (289.56, 76.2), lab("FB"), G, note="1%; at most 100k (10.2.2.5)")
    C("C6", "10uF", (226.06, 87.63), glab("VSYS"), G, note="6.3 V+, X5R, at VIN (Table 10-4)", fp=FP_C0603)
    C("C7", "22uF", (254.0, 87.63), V3, G, note="6.3 V+, X5R, at VOUT (Table 10-3)", fp=FP_C0603)

    # --- The battery connector (its ESD diode), the meter header, and the battery divider: as Rev 0.
    j1 = (190.5, 147.32)
    s.symbol("Connector_Generic:Conn_01x02", "J1", "Battery", j1, rot=180,
             footprint="Connector_JST:JST_PH_S2B-PH-SM4-TB_1x02-1MP_P2.00mm_Horizontal",
             props={"Note": "BL-5C style; pin 2 = BAT+, pin 1 = GND"},
             ref_at=(j1[0] - 2.54, j1[1] - 5.08), val_at=(j1[0] - 2.54, j1[1] + 5.08))
    s.term("Connector_Generic:Conn_01x02", j1, "2", "label", "BAT_CONN", rot=180, length=7.62)
    s.term("Connector_Generic:Conn_01x02", j1, "1", "gnd", rot=180, length=2.54)
    two(s, "Device:D_TVS", "D3", "H5VLD3B", (215.9, 152.4), lab("BAT_CONN"), G, "Diode_SMD:D_SOD-323",
        {"Note": "ESD at the battery connector (CLAUDE.md §10 rule 4)"}, rot=90)
    j2 = (236.22, 147.32)
    s.symbol("Connector_Generic:Conn_01x02", "J2", "Meter", j2, rot=180,
             footprint="Connector_PinHeader_2.54mm:PinHeader_1x02_P2.54mm_Vertical",
             props={"Note": "battery current: jumper fitted normally; PPK2 in series to measure. The sellable board "
                    "may swap it for a 0 ohm link"},
             ref_at=(j2[0] - 2.54, j2[1] - 5.08), val_at=(j2[0] - 2.54, j2[1] + 5.08))
    s.term("Connector_Generic:Conn_01x02", j2, "2", "label", "BAT_CONN", rot=180, length=5.08)
    e = s.term("Connector_Generic:Conn_01x02", j2, "1", "glabel", "VBAT", rot=180, length=15.24)
    s.power("power:PWR_FLAG", e)
    q1 = (152.4, 200.66)
    s.symbol("Transistor_FET:AO3401A", "Q1", "AO3401A", q1, rot=180, footprint=FP_SOT23, props={"LCSC": "C15127"},
             ref_at=(q1[0] - 7.62, q1[1] - 1.27), val_at=(q1[0] - 7.62, q1[1] + 1.27))
    s.term("Transistor_FET:AO3401A", q1, "2", "glabel", "VBAT", rot=180)
    s.term("Transistor_FET:AO3401A", q1, "3", "label", "BATT_TOP", rot=180)
    s.term("Transistor_FET:AO3401A", q1, "1", "label", "BATT_GATE", rot=180)
    R("R10", "1M", (129.54, 200.66), glab("VBAT"), lab("BATT_GATE"), lcsc="C26083", note="holds Q1 off")
    q2 = (193.04, 200.66)
    s.symbol("Transistor_FET:2N7002", "Q2", "2N7002", q2, footprint=FP_SOT23, props={"LCSC": "C8545"},
             ref_at=(q2[0] + 5.08, q2[1] - 1.27), val_at=(q2[0] + 5.08, q2[1] + 1.27))
    s.term("Transistor_FET:2N7002", q2, "1", "glabel", "SENSE_EN", shape="input", length=5.08)
    s.term("Transistor_FET:2N7002", q2, "3", "label", "BATT_GATE")
    s.term("Transistor_FET:2N7002", q2, "2", "gnd")
    R("R11", "1M", (215.9, 198.12), lab("BATT_TOP"), glab("BATT_ADC", "output"), lcsc="C26083", note="1%")
    R("R12", "1M", (228.6, 198.12), glab("BATT_ADC", "output"), G, lcsc="C26083", note="1%")
    C("C8", "100nF", (241.3, 198.12), glab("BATT_ADC", "output"), G, lcsc="C1525")

    # --- The enables' resting state: the processor's pins float through reset and in its deepest sleep, so
    # every rail's enable has a pull-down (1M) and the IrDA shutdown a pull-up (Rev 0 had them on its expander).
    outs = ("LCD_DISP", "LCD_BOOST_EN", "SD_PWR_EN", "NFC_PWR_EN", "IR_RX_PWR", "IR_LED_EN", "IRDA_SD", "SENSE_EN")
    for i, net in enumerate(outs):
        at = (269.24 + 10.16 * i, 160.02)
        if net == "IRDA_SD":
            R(f"R{13 + i}", "100k", at, V3, glab(net, "input"), lcsc="C25741", note="IrDA off at reset")
        else:
            R(f"R{13 + i}", "1M", at, glab(net, "input"), G, lcsc="C26083", note="rail off at reset")

    for ref, net, x in (("TP7", "VBAT", 330.2), ("TP8", "VSYS", 345.44)):
        s.glabel(net, (x, 63.5), 270)
        s.symbol("Connector:TestPoint", ref, net, (x, 63.5), footprint=FP_TP, in_bom=False,
                 ref_at=(x + 2.54, 60.96), val_at=(x + 2.54, 58.42), hide_val=True)
    # --- The bring-up row (user, 2026-12-30): eleven pads at 2.54 mm on the back in one line, for a pogo-pin jig
    # (hardware/rev1/README.md): ground at both ends, the rails, the shared I2C bus and the processor's console UART.
    for i, (net, kind) in enumerate(TEST_ROW):
        x, y = 309.88 + 10.16 * (i % 6), 101.6 + 25.4 * (i // 6)
        s.symbol("Connector:TestPoint", f"TP{20 + i}", net, (x, y), footprint=FP_TP, in_bom=False,
                 props={"Note": f"bring-up row, pad {i + 1}"}, ref_at=(x + 2.54, y - 5.08), val_at=(x + 2.54, y - 2.54))
        if kind == "glabel":
            s.term("Connector:TestPoint", (x, y), "1", "glabel", net, length=5.08)
        else:
            s.term("Connector:TestPoint", (x, y), "1", kind, length=5.08)
    s.text("Bring-up row TP20-TP30 (back, one line, 2.54 mm): GND, 3V3, VSYS, VBAT, VBUS, 5V_LCD, SDA, SCL,\n"
           "DEBUG_TX, DEBUG_RX, GND. DEBUG_TX/RX: the processor's console UART (its pins come with the chip).",
           (304.8, 147.32))
    s.text("Power path: USB-C VBUS or Qi 5 V -> D1/D2 -> BQ25185 IN; SYS = VSYS -> TPS63802 -> +3V3 (every part, and\n"
           "the processor block). USB D+/D- go to the processor (USB_DP / USB_DM; its series resistors, if the chip\n"
           "needs them, are in its block). Enables, charge status and VBUS_DET are the processor's own pins on Rev 1\n"
           "(no TCA6408 or TCA8418). Sleep draw here (typical): BQ25185 4 uA on battery, TPS63802 11 uA + 5.5 uA\n"
           "divider, Q1/Q2 off, the enables' pull-downs 0 (their rails off).", (25.4, 226.06))
    s.text("Layout (hardware/rev1/README.md): the TPS63802 loop as TI's example, drawn by hand; the BQ25185's thermal\n"
           "pad with vias; VSYS, VCHG_IN, BAT_CONN and VBUS in the Power class (0.4 mm); D100 at the connector.",
           (25.4, 251.46))
    return s


def tps610997():
    """TI TPS610997YFF, the fixed 5.0 V version, 6-ball DSBGA (SLVSD88M Table 5-1: A1 VIN, B1 SW, C1 EN, A2 GND,
    B2 VOUT, C2 FB, FB to GND on fixed versions)."""
    return make_ic(
        "TPS610997", "U", "almanac:Texas_DSBGA-6_YFF_0.88x1.23mm_P0.4mm",
        "https://www.ti.com/lit/ds/symlink/tps61099.pdf",
        "Synchronous boost converter, fixed 5.0 V out, 0.7-5.5 V in, 1 uA quiescent, true disconnect",
        left=[("A1", "VIN", "power_in"), None, ("C1", "EN", "input")],
        right=[("B2", "VOUT", "power_out"), None, ("C2", "FB", "input")],
        top=[("B1", "SW", "passive")], bottom=[("A2", "GND", "power_in")], width=15.24,
        keywords="boost regulator memory LCD")


# ---------------------------------------------------------------------------------------------------
# Block 3: the display, its fixed 5 V boost, and the front light (Rev 0's sheet 3, the boost changed)

def block3(path, page):
    s = Sheet("03_display", PROJECT, path, title="Rev 1: the display and the front light", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 3 (hardware/rev1/README.md); Rev 0's sheet 3 with the fixed 5.0 V boost", DRAFT]
    for lib, name in (("power", "GND"), ("Device", "R"), ("Device", "C"), ("Device", "L"),
                      ("Device", "D_Schottky"), ("Connector_Generic", "Conn_01x02"),
                      ("Connector_Generic_MountingPin", "Conn_01x10_MountingPin"), ("Connector", "TestPoint")):
        s.use(f"{lib}:{name}", stock(lib, name))
    s.use("almanac:TPS610997", tps610997())
    s.use("almanac:TPS61160", r0.tps61160())

    def two2(lib, ref, value, at, top, bot, fp, props=None, rot=0, length=2.54):
        dx = 2.54 if rot == 0 else 3.81
        s.symbol(lib, ref, value, at, rot=rot, footprint=fp, props=props or {},
                 ref_at=(at[0] + dx, at[1] - 1.27), val_at=(at[0] + dx, at[1] + 1.27))
        n1, n2 = ("1", "2") if rot == 0 else ("2", "1")
        for n, t in ((n1, top), (n2, bot)):
            s.term(lib, at, n, t[0], t[1] if len(t) > 1 else None, rot=rot, length=length,
                   shape=t[2] if len(t) > 2 else "bidirectional")

    def props(lcsc, note, mpn=""):
        return {k: x for k, x in (("LCSC", lcsc), ("MPN", mpn), ("Note", note)) if x}

    R = lambda ref, v, at, top, bot, lcsc="", note="", fp=FP_R0402: two2(  # noqa: E731
        "Device:R", ref, v, at, top, bot, fp, props(lcsc, note))
    C = lambda ref, v, at, top, bot, lcsc="", note="", fp=FP_C0402: two2(  # noqa: E731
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

    # --- +5V_LCD: the fixed 5.0 V TPS610997 (SLVSD88M: FB to GND on the fixed versions, Table 5-1) from VSYS,
    # enabled by LCD_BOOST_EN (pulled down on sheet 2), fully disconnected when off. Only made in the 6-ball
    # DSBGA (YFF, 0.4 mm pitch): JLCPCB places it; our footprint from TI's land pattern (YFF0006).
    u5 = (205.74, 71.12)
    B = "almanac:TPS610997"
    s.symbol(B, "U5", "TPS610997", u5, props={"MPN": "TPS610997YFFR"},
             ref_at=(u5[0] - 5.08, u5[1] - 10.16), val_at=(u5[0] + 2.54, u5[1] - 10.16))
    s.term(B, u5, "A1", "glabel", "VSYS", length=7.62)
    s.term(B, u5, "C1", "glabel", "LCD_BOOST_EN", length=7.62, shape="input")
    s.term(B, u5, "B1", "label", "SW_LCD", length=5.08)
    s.term(B, u5, "B2", "glabel", "+5V_LCD", length=7.62)
    gnd_pair(B, u5, "C2", "A2")
    two2("Device:L", "L2", "2.2uH", (180.34, 50.8), glab("VSYS"), lab("SW_LCD"), "Inductor_SMD:L_Murata_DFE201610P",
         {"MPN": "DFE201610E-2R2M", "Note": "section 8.2.2.4: 2.2 uH for VOUT above 3 V"})
    C("C14", "10uF", (170.18, 101.6), glab("VSYS"), G, lcsc="C19702", note="10 V+, X5R, at VIN", fp=FP_C0603)
    C("C15", "10uF", (259.08, 101.6), V5, G, lcsc="C15850", note="10 V+, X5R, at VOUT (2 x 10 uF, Figure 8-1)",
      fp=FP_C0805)
    C("C16", "10uF", (271.78, 101.6), V5, G, lcsc="C15850", note="10 V+, X5R, at VOUT", fp=FP_C0805)
    s.glabel("+5V_LCD", (287.02, 66.04), 270)
    s.symbol("Connector:TestPoint", "TP9", "+5V_LCD", (287.02, 66.04), footprint=FP_TP, in_bom=False,
             ref_at=(289.56, 63.5), val_at=(289.56, 60.96), hide_val=True)

    # --- The front light (decisions 2026-11-26): 4 white LEDs in one series string on a TPS61160 (SLVS791E,
    # the typical application), PWM dimming on CTRL from FL_PWM (5-100 kHz; the firmware uses 25 kHz). The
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
    two2("Device:L", "L3", "22uH", (180.34, 132.08), glab("VSYS"), lab("FL_SW"),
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
           "(still image), TPS610997 about 1 uA, no divider. Off: the TPS610997 disconnects its output.\n"
           "SCLK, SI, SCS are driven low and DISP is pulled low while the panel is off, so nothing back-powers it.",
           (25.4, 205.74))
    s.text("Front light (QBLP617-IW x 4, decisions 2026-12-25): FL_PWM into CTRL (internal 800k pull-down); CTRL low for 2.5 ms shuts the TPS61160 down\n"
           "(under 1 uA). LED current 9.1 mA at full duty (R25 22 ohm; tuned on Rev 0).\n"
           "The PWM's low time (under 40 us at 25 kHz) stays far below the 260 us that would select EasyScale.\n"
           "Layout (user, CLAUDE.md §10): both boosts' input and output capacitor loops; the FPC at the panel's tail.",
           (25.4, 233.68))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 6: buttons on the processor's own pins, diode-ORed to one wake line

KEYS = [  # (ref, net, side key?): Rev 0's switches and parts, without the matrix
    ("SW2", "KEY_APP1", False), ("SW3", "KEY_APP2", False), ("SW5", "KEY_APP3", False), ("SW6", "KEY_APP4", False),
    ("SW7", "KEY_UP", False), ("SW9", "KEY_DOWN", False), ("SW10", "KEY_LEFT", False), ("SW11", "KEY_RIGHT", False),
    ("SW4", "KEY_VOL_UP", True), ("SW8", "KEY_VOL_DOWN", True), ("SW1", "KEY_POWER", True),
]


def block6(path, page):
    s = Sheet("06_buttons", PROJECT, path, title="Rev 1: buttons on their own pins", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 6 (hardware/rev1/README.md): no keypad chip on Rev 1", DRAFT]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("Device", "R"), ("Device", "D"),
                      ("Switch", "SW_Push")):
        s.use(f"{lib}:{name}", stock(lib, name))
    for i, (sw, net, side) in enumerate(KEYS):
        x, y = 55.88 + 50.8 * (i % 6), 63.5 + 30.48 * (i // 6)
        s.symbol("Switch:SW_Push", sw, net[4:].replace("_", " ").lower(), (x, y),
                 footprint="Button_Switch_SMD:SW_SPST_B3U-3000P" if side else "Button_Switch_SMD:SW_SPST_TS-1088-xR020",
                 props={"MPN": "B3U-3000P", "LCSC": "C963349", "Note": "right side, pressed from the edge"} if side
                 else {"MPN": "TS-1088-AR02016", "LCSC": "C720477"},
                 ref_at=(x, y - 3.81), val_at=(x, y + 3.81))
        s.term("Switch:SW_Push", (x, y), "1", "glabel", net, length=5.08)
        s.term("Switch:SW_Push", (x, y), "2", "gnd", length=2.54)
        # the wake diodes in rows of their own below: cathode (pin 1) at the key, anode at WAKE_INT
        d = (x, 152.4 + 30.48 * (i // 6))
        s.symbol("Device:D", f"D{5 + i}", "1N4148W", d, footprint="Diode_SMD:D_SOD-123",
                 props={"LCSC": "C81598", "Note": "wake OR: the key pulls WAKE_INT low"},
                 ref_at=(d[0], d[1] - 3.81), val_at=(d[0], d[1] + 3.81))
        s.term("Device:D", d, "1", "glabel", net, length=5.08)
        s.term("Device:D", d, "2", "glabel", "WAKE_INT", length=5.08, shape="output")
    two(s, "Device:R", "R27", "47k", (345.44, 152.4), V3, glab("WAKE_INT", "output"), FP_R0402,
        {"LCSC": "C25792", "Note": "WAKE_INT's pull-up (open drain: the keys' diodes and NFC's wake, sheet 8)"})
    s.text("Each key is on its own processor pin (KEY_*), active low: the processor's internal pull-ups read them\n"
           "while awake. Asleep, a press pulls WAKE_INT low through the key's diode (about 0.4 V at 70 uA), which\n"
           "wakes the processor even with its key pins' pulls off; the NFC chip's wake (sheet 8) shares the line.\n"
           "No pull-ups on the keys: nothing draws until a key is pressed. Power and volume on the right edge\n"
           "(B3U-3000P), the four app keys and the 4-way pad below the screen (TS-1088, 2.0 mm: a basic part), as Rev 0's places.",
           (25.4, 254.0))
    return s




# ---------------------------------------------------------------------------------------------------
# Block 12: Qi wireless charging on the board (BQ51013C; user, 2026-12-28)

def bq51013c():
    """TI BQ51013C, VQFN-20 RHL (SLUSFU9A Table 6-1; pad 21 the thermal pad, to PGND)."""
    return make_ic(
        "BQ51013C", "U", "Package_DFN_QFN:Texas_VQFN-RHL-20_ThermalVias", "https://www.ti.com/lit/ds/symlink/bq51013c.pdf",
        "Qi (WPC v1.3) wireless power receiver, 5 V 1 A out, synchronous rectifier, LDO, FOD reporting",
        left=[("2", "AC1", "passive"), ("19", "AC2", "passive"), None, ("3", "BOOT1", "passive"),
              ("17", "BOOT2", "passive"), None, ("6", "COMM1", "open_collector"), ("15", "COMM2", "open_collector"),
              None, ("5", "CLAMP1", "open_collector"), ("16", "CLAMP2", "open_collector"), None, ("9", "AD", "input"),
              ("8", "AD-EN", "output")],
        right=[("18", "RECT", "power_out"), ("4", "OUT", "power_out"), None, ("7", "~{CHG}", "open_collector"),
               ("13", "TS/CTRL", "input"), None, ("10", "EN1", "input"), ("11", "EN2", "input"), None,
               ("12", "ILIM", "passive"), ("14", "FOD", "input")],
        bottom=[("1", "PGND", "power_in"), ("20", "PGND", "passive"), ("21", "EP", "passive")],
        width=25.4, keywords="Qi wireless power receiver")


def block12(path, page):
    s = Sheet("12_qi", PROJECT, path, title="Rev 1: Qi wireless charging (BQ51013C)", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 12 (hardware/rev1/README.md, docs/parts-proposals.md): the receiver on the board", DRAFT]
    for lib, name in (("power", "GND"), ("Device", "R"), ("Device", "C"), ("Connector_Generic", "Conn_01x02"),
                      ("Connector", "TestPoint")):
        s.use(f"{lib}:{name}", stock(lib, name))
    s.use("almanac:BQ51013C", bq51013c())
    FP_C1206 = "Capacitor_SMD:C_1206_3216Metric"
    Cp = lambda ref, v, at, top, bot, fp=FP_C0402, note="", dnp=False: (  # noqa: E731
        s.symbol("Device:C", ref, v, at, footprint=fp, props={"Note": note} if note else {}, in_bom=not dnp, dnp=dnp,
                 ref_at=(at[0] + 2.54, at[1] - 1.27), val_at=(at[0] + 2.54, at[1] + 1.27)),
        s.term("Device:C", at, "1", top[0], top[1] if len(top) > 1 else None),
        s.term("Device:C", at, "2", bot[0], bot[1] if len(bot) > 1 else None))
    Rr = lambda ref, v, at, top, bot, note="": two(s, "Device:R", ref, v, at, top, bot, FP_R0402,  # noqa: E731
                                                   {"Note": note} if note else {})

    # --- The coil (WR222230-26M8-G, 27 uH, 22 mm round: SLUSFU9A Table 9-1, 50-500 mA) on J121; stacked with the
    # NFC loop as one assembly on the battery door (user, 2026-12-25 and 2026-12-28), the NFC loop's leads on sheet 8
    # (J7): both pairs on one tab on the door with spring pins, gold pads on the board.
    j = (40.64, 99.06)
    s.symbol("Connector_Generic:Conn_01x02", "J121", "Qi coil", j,
             footprint="almanac:ContactPads_1x02_P2.54mm", in_bom=False,
             props={"Note": "gold pads: the coil (TDK WR222230-26M8-G, or one measured to match) is on the battery "
                    "door, its tab's spring pins press here (user 2026-12-28)"},
             ref_at=(j[0] - 2.54, j[1] - 5.08), val_at=(j[0] - 2.54, j[1] + 7.62))
    s.term("Connector_Generic:Conn_01x02", j, "1", "label", "QI_COIL", length=7.62)
    s.term("Connector_Generic:Conn_01x02", j, "2", "label", "QI_AC2", length=7.62)
    # Dual resonance (section 9.2.1.2.2, Equation 5): C1 series to 100 kHz on Ls' (the coil measured in the case
    # on the WPC fixture), C2 parallel to 1 MHz on Ls. Starting values for Ls = 27 uH and Ls' about 30 uH:
    # C1 = 86 nF (47 + 39, a third place spare), C2 = 0.95 nF (1 nF). Recompute after measuring; 25 V+, C0G.
    Cp("C136", "47nF", (76.2, 78.74), ("label", "QI_COIL"), ("label", "QI_AC1"), FP_C1206, "C1 (series), C0G 50 V")
    Cp("C137", "39nF", (88.9, 78.74), ("label", "QI_COIL"), ("label", "QI_AC1"), FP_C1206, "C1 (series), C0G 50 V")
    Cp("C138", "DNP", (101.6, 78.74), ("label", "QI_COIL"), ("label", "QI_AC1"), FP_C1206,
       "C1 trim: fitted only if Ls' says so", dnp=True)
    Cp("C139", "1nF", (88.9, 116.84), ("label", "QI_AC1"), ("label", "QI_AC2"), FP_C0402, "C2 (parallel), C0G 50 V")
    # BOOT, COMM and CLAMP capacitors (section 9.2.1.2.4: 10 nF, 22 nF, 470 nF, 25 V+), each from its pin to its AC.
    X = "almanac:BQ51013C"
    u = (200.66, 101.6)
    s.symbol(X, "U130", "BQ51013C", u, props={"Note": "WPC v1.3; LCSC carries the Q1 grade in the same package"},
             ref_at=(u[0] - 7.62, u[1] - 21.59), val_at=(u[0] + 2.54, u[1] - 21.59))
    for n, net in (("2", "QI_AC1"), ("19", "QI_AC2"), ("3", "QI_BOOT1"), ("17", "QI_BOOT2"), ("6", "QI_COMM1"),
                   ("15", "QI_COMM2"), ("5", "QI_CLAMP1"), ("16", "QI_CLAMP2"), ("18", "QI_RECT"), ("14", "QI_FOD"),
                   ("12", "QI_ILIM")):
        s.term(X, u, n, "label", net, length=7.62)
    s.term(X, u, "9", "gnd", length=5.08)
    s.term(X, u, "8", "nc")
    s.term(X, u, "7", "nc")
    s.term(X, u, "4", "glabel", "QI_5V", length=7.62, shape="output")
    s.term(X, u, "10", "glabel", "QI_OFF", length=7.62, shape="input")
    s.term(X, u, "11", "glabel", "QI_OFF", length=17.78, shape="input")
    s.term(X, u, "13", "label", "QI_TS", length=7.62)
    for n in ("1", "20", "21"):
        s.term(X, u, n, "gnd", length=5.08)
    for i, (ref, v, a, b, fp, note) in enumerate((
            ("C130", "10nF", "QI_BOOT1", "QI_AC1", FP_C0402, "BOOT1 to AC1, 50 V"),
            ("C131", "10nF", "QI_BOOT2", "QI_AC2", FP_C0402, "BOOT2 to AC2, 50 V"),
            ("C132", "22nF", "QI_COMM1", "QI_AC1", FP_C0402, "COMM1 to AC1 (47 nF if the TX misses packets)"),
            ("C133", "22nF", "QI_COMM2", "QI_AC2", FP_C0402, "COMM2 to AC2"),
            ("C134", "470nF", "QI_CLAMP1", "QI_AC1", FP_C0603, "CLAMP1 to AC1, 25 V"),
            ("C135", "470nF", "QI_CLAMP2", "QI_AC2", FP_C0603, "CLAMP2 to AC2, 25 V"))):
        Cp(ref, v, (48.26 + 17.78 * i, 167.64), ("label", a), ("label", b), fp, note)

    # --- RECT and OUT (section 9.2.1.2.7): 2 x 10 uF + 100 nF on RECT, 10 uF on OUT, 25 V parts (RECT clamps at 15 V).
    for i, (ref, v, fp) in enumerate((("C140", "10uF", FP_C0805), ("C141", "10uF", FP_C0805), ("C142", "100nF", FP_C0603))):
        Cp(ref, v, (264.16 + 12.7 * i, 63.5), ("label", "QI_RECT"), G, fp, "RECT filter, 25 V+")
    Cp("C143", "10uF", (302.26, 63.5), ("glabel", "QI_5V", "output"), G, FP_C0805, "OUT, 25 V")
    # FOD and current limit (section 9.2.1.2.6, Figure 9-1): ROS from RECT to FOD, R1 from ILIM to FOD, RFOD from
    # FOD to ground; two places each for the FOD calibration (TI's tool). IMAX = KIMAX / (R1 + RFOD) = 262 / 530 =
    # 0.49 A (the coil's 500 mA; the BQ25185 takes less), hardware limit 314 / 530 = 0.59 A.
    Rr("R130", "20k", (264.16, 109.22), ("label", "QI_RECT"), ("label", "QI_ROS"), "ROS (TI default), calibrate")
    Rr("R131", "0", (264.16, 147.32), ("label", "QI_ROS"), ("label", "QI_FOD"), "ROS's second place")
    Rr("R134", "330", (284.48, 109.22), ("label", "QI_ILIM"), ("label", "QI_FOD"), "R1: ILIM to FOD, 1%")
    Rr("R132", "200", (304.8, 109.22), ("label", "QI_FOD"), ("label", "QI_RFOD"), "RFOD (TI default 196), calibrate")
    Rr("R133", "0", (304.8, 147.32), ("label", "QI_RFOD"), G, "RFOD's second place")
    # TS/CTRL: 10k to ground without an NTC (Table 6-1); QI_OFF drives EN1 and EN2 together: high sends End Power
    # Transfer 0x01 (charge complete) and the pad stops (section 9.2.1.2.5); both have internal pull-downs.
    Rr("R137", "10k", (264.16, 185.42), ("label", "QI_TS"), G, "TS without an NTC (an NTC on the back is possible)")
    # "Power present" for the firmware, as Rev 0: 68k / 100k from QI_5V to QI_STAT (3.0 V at 5 V; 30 uA only on a pad).
    Rr("R135", "68k", (304.8, 185.42), ("glabel", "QI_5V", "output"), ("glabel", "QI_STAT", "output"), "status divider")
    Rr("R136", "100k", (325.12, 185.42), ("glabel", "QI_STAT", "output"), G, "status divider")
    s.glabel("QI_5V", (337.82, 58.42), 270, "output")
    s.symbol("Connector:TestPoint", "TP130", "QI_5V", (337.82, 58.42), footprint=FP_TP, in_bom=False,
             ref_at=(340.36, 55.88), val_at=(340.36, 53.34), hide_val=True)

    s.text("BQ51013C (TI SLUSFU9A, Figure 9-1). Its 5 V joins USB at the charger's input through D2 (sheet 2). AD to\n"
           "ground: the diodes on sheet 2 share the two inputs, so the chip's wired-adapter switch is not used.\n"
           "~{CHG} unused (QI_STAT from the divider, as Rev 0 and the firmware). Nothing here draws off a pad.\n"
           "NFC on a pad: the firmware turns NFC listening and Wake on NFC tap off while QI_STAT is high.\n"
           "To do at bring-up: measure Ls' with the coil in the case and recompute C1/C2 (Equation 5, Q > 77);\n"
           "FOD calibration (TI's tool) sets ROS and RFOD; COMM to 47 nF if the pad loses packets.\n"
           "Layout (TI section 10): AC1/AC2, the resonant and BOOT/COMM/CLAMP capacitors in a tight loop next to\n"
           "the chip; RECT capacitors at the pin; thermal pad with vias to PGND; nothing under the coil but ferrite.",
           (25.4, 218.44))
    return s

# ---------------------------------------------------------------------------------------------------
# Block 13: sound (new on Rev 1): the stereo codec, two speakers and the headphone jack (docs/audio-out.md)

def tlv320aic3110():
    """TI TLV320AIC3110IRHB, VQFN-32 (SLAS647C Table 4-1; pad 33 the thermal pad, to ground). The DAC3101 with a
    mono ADC: the same package and pins but 4 (DOUT), 13-15 (MIC1LP, MIC1RP, MIC1LM)."""
    return make_ic(
        "TLV320AIC3110", "U", "Package_DFN_QFN:Texas_RHB0032E_VQFN-32-1EP_5x5mm_P0.5mm_EP3.45x3.45mm_ThermalVias",
        "https://www.ti.com/lit/ds/symlink/tlv320aic3110.pdf",
        "Audio codec: stereo DAC, mono ADC with mic PGA and bias, headphone driver, headset detection, stereo 1.3 W "
        "class-D speaker drivers; I2C 0x18, I2S",
        left=[("3", "DVDD", "power_in"), ("2", "IOVDD", "power_in"), None, ("31", "~{RESET}", "input"),
              ("32", "GPIO1", "bidirectional"), None, ("7", "BCLK", "bidirectional"), ("6", "WCLK", "bidirectional"),
              ("5", "DIN", "input"), ("8", "MCLK", "input"), None, ("9", "SDA", "bidirectional"),
              ("10", "SCL", "input"), None, ("4", "DOUT", "output")],
        right=[("27", "HPL", "output"), ("30", "HPR", "output"), None, ("22", "SPLP", "output"),
               ("19", "SPLM", "output"), ("26", "SPRP", "output"), ("23", "SPRM", "output"), None,
               ("12", "MICBIAS", "power_out"), ("11", "VOL/MICDET", "input"), None, ("13", "MIC1LP", "input"),
               ("14", "MIC1RP", "input"), ("15", "MIC1LM", "input")],
        top=[("17", "AVDD", "power_in"), ("28", "HPVDD", "power_in"), ("21", "SPLVDD", "power_in"),
             ("24", "SPRVDD", "power_in")],
        bottom=[("1", "IOVSS", "power_in"), ("18", "DVSS", "power_in"), ("16", "AVSS", "power_in"),
                ("29", "HPVSS", "power_in"), ("20", "SPLVSS", "power_in"), ("25", "SPRVSS", "power_in"),
                ("33", "EP", "passive")],
        width=30.48, keywords="audio codec DAC ADC microphone class-D headphone")


def t3902():
    """TDK InvenSense T3902 (MMICT3902-00-012), bottom-port PDM microphone, LGA-5 3.5 x 2.65 (DS-000357 Table 9).
    Its land pattern (Figure 14) is the same as Knowles' LGA-5 in KiCad's library: pads, ring and port hole."""
    return make_ic(
        "T3902", "U", "Sensor_Audio:Knowles_LGA-5_3.5x2.65mm", "https://invensense.tdk.com/products/digital/t3902/",
        "PDM MEMS microphone, bottom port, 1.65-3.63 V, 64 dBA SNR; sleeps (12 uA) with its clock under 200 kHz",
        left=[("4", "CLK", "input"), ("2", "SELECT", "input"), ("3", "GND", "power_in")],
        right=[("1", "DATA", "tri_state")], top=[("5", "VDD", "power_in")], width=22.86, keywords="microphone PDM MEMS")


def block13(path, page):
    s = Sheet("13_sound", PROJECT, path, title="Rev 1: sound: codec, speakers, microphone and headphone jack", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 13 (hardware/rev1/README.md, docs/audio-out.md): new on Rev 1", DRAFT]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("Device", "R"), ("Device", "C"),
                      ("Device", "FerriteBead"), ("Device", "D_TVS"), ("Device", "L"), ("Power_Management", "TPS22917DBV"),
                      ("Regulator_Linear", "TLV73318PDBV"), ("Connector_Audio", "AudioJack4"),
                      ("Connector_Generic", "Conn_01x02"), ("Connector", "TestPoint")):
        s.use(f"{lib}:{name}", stock(lib, name))
    s.use("almanac:TLV320AIC3110", tlv320aic3110())
    s.use("almanac:T3902", t3902())
    FP_C1206 = "Capacitor_SMD:C_1206_3216Metric"
    A3, A18 = lab("AOUT_3V3"), lab("AOUT_1V8")
    C = lambda ref, v, at, top, fp=FP_C0402, note="": two(  # noqa: E731
        s, "Device:C", ref, v, at, top, G, fp, {"Note": note} if note else {})

    # --- The codec's switched supply: TPS22917 (as Rev 0's card, SLVSEJ5) from +3V3 for AVDD and HPVDD, and the
    # TLV73318 (1.8 V, SBVS235) after it for DVDD. IOVDD stays on +3V3 so the shared I2C bus never sees an
    # unpowered input; SPLVDD/SPRVDD on VSYS, straight from the battery side (section 6.3.10.12.2: 2.7-5.5 V).
    L = "Power_Management:TPS22917DBV"
    u102 = (60.96, 55.88)
    s.symbol(L, "U102", "TPS22917DBV", u102, footprint="Package_TO_SOT_SMD:SOT-23-6",
             ref_at=(u102[0] - 2.54, u102[1] - 10.16), val_at=(u102[0] + 5.08, u102[1] - 10.16))
    s.term(L, u102, "1", "3v3", length=5.08)
    s.term(L, u102, "3", "glabel", "AOUT_EN", length=7.62, shape="input")
    s.term(L, u102, "2", "gnd")
    s.term(L, u102, "6", "label", "AOUT_3V3", length=7.62)
    s.term(L, u102, "5", "label", "AOUT_QOD", length=7.62)
    s.term(L, u102, "4", "nc")
    two(s, "Device:R", "R106", "100", (88.9, 83.82), A3, lab("AOUT_QOD"), FP_R0402,
        {"Note": "QOD resistor: the rail discharges when switched off"})
    two(s, "Device:R", "R105", "1M", (27.94, 83.82), glab("AOUT_EN", "input"), G, FP_R0402,
        {"Note": "holds the codec off while the processor starts or sleeps"})
    C("C114", "1uF", (40.64, 83.82), V3, note="at the switch's VIN")
    C("C115", "1uF", (101.6, 83.82), A3, note="at the switch's VOUT")
    R = "Regulator_Linear:TLV73318PDBV"
    u103 = (60.96, 119.38)
    s.symbol(R, "U103", "TLV73318PDBV", u103, footprint="Package_TO_SOT_SMD:SOT-23-5",
             ref_at=(u103[0] - 2.54, u103[1] - 8.89), val_at=(u103[0] + 5.08, u103[1] - 8.89))
    s.term(R, u103, "1", "label", "AOUT_3V3", length=5.08)
    s.term(R, u103, "3", "label", "AOUT_3V3", length=5.08)
    s.term(R, u103, "2", "gnd")
    s.term(R, u103, "5", "label", "AOUT_1V8", length=7.62)
    s.term(R, u103, "4", "nc")
    C("C116", "1uF", (40.64, 144.78), A3, note="at the LDO's IN")
    C("C117", "1uF", (88.9, 144.78), A18, note="at the LDO's OUT (1 uF minimum, SBVS235)")
    s.label("AOUT_1V8", (101.6, 139.7), 270)
    s.symbol("Connector:TestPoint", "TP100", "AOUT_1V8", (101.6, 139.7), footprint=FP_TP, in_bom=False,
             ref_at=(104.14, 137.16), val_at=(104.14, 134.62), hide_val=True)

    # --- The codec (SLAS666B Figure 7-1; the AIC3110 since 2026-12-31: SLAS647C Figure 8-1, the same supplies).
    X = "almanac:TLV320AIC3110"
    u = (205.74, 114.3)
    s.symbol(X, "U101", "TLV320AIC3110", u, props={"Note": "I2C address 0x18"},
             ref_at=(u[0] - 12.7, u[1] - 30.48), val_at=(u[0] + 2.54, u[1] - 30.48))
    s.term(X, u, "17", "label", "AOUT_3V3", length=7.62)
    s.term(X, u, "28", "label", "AOUT_3V3", length=22.86)
    s.term(X, u, "21", "glabel", "VSYS", length=7.62)
    s.term(X, u, "24", "glabel", "VSYS", length=22.86)
    s.term(X, u, "3", "label", "AOUT_1V8", length=7.62)
    s.term(X, u, "2", "3v3", length=25.4)
    s.term(X, u, "31", "glabel", "AOUT_RST", length=7.62, shape="input")
    s.term(X, u, "32", "glabel", "AOUT_INT", length=7.62, shape="output")
    for n, net in (("7", "I2S_BCLK"), ("6", "I2S_WCLK"), ("5", "I2S_DIN")):
        s.term(X, u, n, "glabel", net, length=7.62, shape="input")
    s.term(X, u, "4", "glabel", "I2S_DOUT", length=7.62, shape="output")
    s.term(X, u, "8", "gnd", length=5.08)
    s.term(X, u, "9", "glabel", "I2C_SDA", length=7.62)
    s.term(X, u, "10", "glabel", "I2C_SCL", length=7.62, shape="input")
    for n in ("1", "18", "16", "29", "20", "25", "33"):
        s.term(X, u, n, "gnd", length=5.08)
    for n, net in (("27", "HPL"), ("30", "HPR"), ("22", "SPLP"), ("19", "SPLM"), ("26", "SPRP"), ("23", "SPRM"),
                   ("12", "MICBIAS"), ("11", "MIC"), ("13", "MIC1LP"), ("14", "MIC1RP"), ("15", "MIC1LM")):
        s.term(X, u, n, "label", net, length=7.62)
    two(s, "Device:R", "R103", "100k", (152.4, 81.28), glab("AOUT_RST", "input"), G, FP_R0402,
        {"Note": "holds the codec in reset while DVDD comes up (section 6.3.2) and while the processor starts"})
    # Decoupling at each supply pin (Figure 7-1): 100 nF + 10 uF, 100 nF + 22 uF on each speaker supply.
    caps = [("C102", "22uF", "C108", glab("VSYS"), "SPLVDD", FP_C0805), ("C103", "22uF", "C109", glab("VSYS"), "SPRVDD", FP_C0805),
            ("C104", "10uF", "C110", A3, "AVDD", FP_C0603), ("C105", "10uF", "C111", A3, "HPVDD", FP_C0603),
            ("C106", "10uF", "C112", A18, "DVDD", FP_C0603), ("C107", "10uF", "C113", V3, "IOVDD", FP_C0603)]
    for i, (big, bv, small, net, pin, fp) in enumerate(caps):
        x = 142.24 + 20.32 * i
        C(big, bv, (x, 172.72), net, fp=fp, note=f"at {pin}")
        C(small, "100nF", (x + 10.16, 172.72), net, note=f"at {pin}")

    # --- Speakers: two 8 ohm speakers, BTL class-D straight from the pins (filterless, short leads), on PicoBlade.
    J = "Connector_Generic:Conn_01x02"
    for ref, name, p, m, y in (("J102", "Speaker L", "SPLP", "SPLM", 63.5), ("J103", "Speaker R", "SPRP", "SPRM", 81.28)):
        s.symbol(J, ref, name, (287.02, y), footprint="Connector_Molex:Molex_PicoBlade_53261-0271_1x02-1MP_P1.25mm_Horizontal",
                 props={"Note": "8 ohm speaker 2015BOXCF (LCSC C49247025), bottom edge beside the USB-C; pin 1 +"},
                 ref_at=(289.56, y - 2.54), val_at=(289.56, y + 5.08))
        s.term(J, (287.02, y), "1", "label", p, length=7.62)
        s.term(J, (287.02, y), "2", "label", m, length=7.62)

    # --- The jack: 4-pole (CTIA: tip L, ring 1 R, ring 2 ground, sleeve mic). The codec's headset detection
    # (section 6.3.10.5, Figure 6-17) watches the mic contact, biased from MICBIAS through R104: a 3-pole plug's
    # sleeve grounds it, a headset's mic loads it. HPL/HPR single-ended through 100 uF (about 50 Hz into 32 ohm).
    # The cable is the FM antenna (Skyworks AN383 section 3, Figure 9, Table 12): its ground conductor (ring 2)
    # reaches ground through LMATCH (L100, 270 nH, Q >= 15), so audio returns at DC while the conductor floats at
    # FM; FM_ANT goes to FMI on the radio sheet. Every other conductor gets a 2.5 kOhm bead at the jack; ESD over
    # 1 pF sits behind the beads (D101-D103), and the antenna's own diode (D104) is under 1 pF.
    C2 = lambda ref, at, a, b: two(s, "Device:C", ref, "100uF", at, lab(a), lab(b), FP_C1206,  # noqa: E731
                                  {"Note": "6.3 V X5R, headphone coupling"})
    C2("C100", (271.78, 116.84), "HPL", "HPL_C")
    C2("C101", (284.48, 116.84), "HPR", "HPR_C")
    F = lambda ref, at, a, b, note: two(s, "Device:FerriteBead", ref, "2k5", at, lab(a), lab(b),  # noqa: E731
                                       "Inductor_SMD:L_0603_1608Metric", {"Note": note})
    F("FB100", (271.78, 152.4), "HPL_C", "JACK_L", "2.5 kOhm at 100 MHz, at the jack (AN383)")
    F("FB101", (284.48, 152.4), "HPR_C", "JACK_R", "2.5 kOhm at 100 MHz, at the jack (AN383)")
    F("FB103", (309.88, 152.4), "MIC", "MIC_J", "2.5 kOhm at 100 MHz, at the jack (AN383)")
    two(s, "Device:L", "L100", "270nH", (342.9, 157.48), glab("FM_ANT", "output"), G,
        "Inductor_SMD:L_0805_2012Metric", {"Note": "LMATCH (AN383): the cable's ground to ground; tune on the board"})
    two(s, "Device:D_TVS", "D104", "ESD9L5.0ST5G", (370.84, 157.48), glab("FM_ANT", "output"), G,
        "Diode_SMD:D_0402_1005Metric", {"Note": "0.6 pF: the antenna conductor's ESD (AN383: under 1 pF)"}, rot=90)
    two(s, "Device:R", "R104", "2.2k", (322.58, 137.16), lab("MICBIAS"), lab("MIC"), FP_R0402,
        {"Note": "mic bias for headset detection (Figure 6-17)"})
    JK = "Connector_Audio:AudioJack4"
    jk = (330.2, 104.14)
    s.symbol(JK, "J101", "Headphones", jk, footprint="Connector_Audio:Jack_3.5mm_KoreanHropartsElec_PJ-320D-4A_Horizontal",
             props={"Note": "bottom edge near the left corner, 10 mm in (user, 2026-12-25)"},
             ref_at=(jk[0], jk[1] - 10.16), val_at=(jk[0], jk[1] + 10.16))
    for n, net in (("T", "JACK_L"), ("R1", "JACK_R"), ("S", "MIC_J")):
        s.term(JK, jk, n, "label", net, length=7.62)
    s.term(JK, jk, "R2", "glabel", "FM_ANT", length=7.62, shape="output")
    for i, (ref, net) in enumerate((("D101", "HPL_C"), ("D102", "HPR_C"), ("D103", "MIC"))):
        two(s, "Device:D_TVS", ref, "PESD5V0S1BBN", (355.6 + 20.32 * i, 63.5), lab(net), G, "Diode_SMD:D_SOD-523",
            {"Note": "ESD behind the bead (8 pF, AN383): bidirectional, the coupled audio swings both ways"}, rot=90)

    # --- The radio's audio (Si4735 LOUT/ROUT, the next sheet) into the output mixer through 1 uF.
    # MIC1LP reaches the left output mixer, MIC1RP the right (SLAS647C Table 4-1), so the radio stays stereo.
    two(s, "Device:C", "C118", "1uF", (271.78, 193.04), lab("MIC1LP"), glab("RADIO_L", "input"), FP_C0402,
        {"Note": "coupling, the radio's left"})
    two(s, "Device:C", "C119", "1uF", (284.48, 193.04), lab("MIC1RP"), glab("RADIO_R", "input"), FP_C0402,
        {"Note": "coupling, the radio's right"})
    # A headset's microphone into the recorder: the sleeve contact (biased through R104, watched on MICDET) through
    # 1 uF to MIC1LM, the mic PGA's single-ended input (Figure 7-33, the layout example's 1 uF).
    two(s, "Device:C", "C145", "1uF", (309.88, 193.04), lab("MIC1LM"), lab("MIC"), FP_C0402,
        {"Note": "coupling, the headset's microphone"})

    # --- The built-in microphone (user 2026-12-31: one, on the bottom edge; no earpiece). A PDM MEMS microphone
    # straight to the processor (PIO on the RP2350B, the I2S peripheral's PDM input on an ESP32): the codec's only
    # spare input is the headset's, and its own digital-mic input would take DIN from the speakers. On AOUT_3V3,
    # so it is off with the codec; SELECT low: data valid on CLK's rising edge (DS-000357 Figure 1). The board has
    # a 0.5-1 mm hole under its port; the case ducts it to a pinhole in the bottom edge (mech.py MIC).
    M = "almanac:T3902"
    um = (170.18, 203.2)
    s.symbol(M, "U104", "T3902", um, props={"Note": "bottom edge, right of the USB-C (rev1/mech.py MIC); the footprint's 0.5 mm "
                                                    "hole through the board under its port"},
             ref_at=(um[0] - 2.54, um[1] - 10.16), val_at=(um[0] + 5.08, um[1] - 10.16))
    s.term(M, um, "5", "label", "AOUT_3V3", length=5.08)
    s.term(M, um, "3", "gnd", length=12.7)
    s.term(M, um, "2", "gnd", length=5.08)
    s.term(M, um, "4", "glabel", "MIC_CLK", length=7.62, shape="input")
    s.term(M, um, "1", "glabel", "MIC_DATA", length=7.62, shape="output")
    C("C146", "100nF", (195.58, 218.44), A3, note="at the microphone's VDD (DS-000357: X7R, at pin 5)")

    s.text("Power (section 6.3.1): SPLVDD/SPRVDD (VSYS) and IOVDD (+3V3) are always there; AOUT_EN brings AVDD, HPVDD\n"
           "and, through the LDO, DVDD, with AOUT_RST held low until DVDD is up. Off (AOUT_EN low) the codec draws\n"
           "only leakage from VSYS (to measure). VSYS below AVDD (a nearly flat battery under 3.3 V) only raises that\n"
           "leakage (Table 4.3 note 1). Detection needs AVDD: the rail stays on while the device is awake.\n"
           "No MCLK: the PLL runs from BCLK (docs/audio-out.md). Recording: a headset's mic through the codec (I2S_DOUT);\n"
           "the board's microphone U104 as PDM to the processor. Drive MIC_CLK low while AOUT_3V3 is off.\n"
           "Layout: thermal pad to ground with vias (section 9), speaker traces short and paired; the 100 uF and beads\n"
           "near the jack; MIC_CLK and MIC_DATA away from the speaker traces.", (25.4, 233.68))
    return s


# ---------------------------------------------------------------------------------------------------
# Block 14: the FM / AM radio (new on Rev 1; docs/radio.md)

def si4732():
    """Skyworks Si4732-A10, SOIC-16 (Si4732-A10 data sheet, 2021-09-13, pin assignments; the Si473x-D60 family
    data sheet Rev 1.2 for the circuit around it)."""
    return make_ic(
        "Si4732-A10", "U", "Package_SO:SOIC-16_3.9x9.9mm_P1.27mm",
        "https://www.skyworksinc.com/-/media/Skyworks/SL/documents/public/data-sheets/Si4732-A10.pdf",
        "AM/FM/SW/LW/RDS broadcast receiver, analog or digital audio out, I2C (0x11 with SEN low) or 3-wire",
        left=[("9", "~{RST}", "input"), ("11", "SCLK", "input"), ("12", "SDIO", "bidirectional"), None,
              ("4", "GPO1", "bidirectional"), ("3", "GPO2/~{INT}", "bidirectional"), None, ("13", "RCLK", "input"),
              ("2", "GPO3/DCLK", "bidirectional"), None, ("10", "~{SEN}", "input")],
        right=[("1", "LOUT/DFS", "output"), ("16", "ROUT/DOUT", "output"), None, ("6", "FMI", "input"),
               ("8", "AMI", "input"), None, ("5", "NC", "no_connect")],
        top=[("14", "VDD", "power_in")], bottom=[("15", "GND", "power_in"), ("7", "RFGND", "power_in")],
        width=27.94, keywords="radio receiver FM AM RDS")


def block14(path, page):
    s = Sheet("14_radio", PROJECT, path, title="Rev 1: FM / AM radio (Si4732)", page=page)
    s.date, s.rev = DATE, "0.1"
    s.comments = ["Block 14 (hardware/rev1/README.md, docs/radio.md): new on Rev 1", DRAFT]
    for lib, name in (("power", "GND"), ("power", "+3V3"), ("Device", "R"), ("Device", "C"),
                      ("Device", "Crystal"), ("Transistor_FET", "BSS138"), ("Power_Management", "TPS22917DBV"),
                      ("Connector_Generic", "Conn_01x02"), ("Connector", "TestPoint")):
        s.use(f"{lib}:{name}", stock(lib, name))
    s.use("almanac:Si4732-A10", si4732())
    V = lab("RADIO_3V3")
    C = lambda ref, v, at, top, bot=G, fp=FP_C0402, note="": two(  # noqa: E731
        s, "Device:C", ref, v, at, top, bot, fp, {"Note": note} if note else {})

    # --- Its supply: a TPS22917 (as the codec's) from +3V3, on only while the radio plays (CLAUDE.md §3).
    L = "Power_Management:TPS22917DBV"
    u121 = (60.96, 55.88)
    s.symbol(L, "U121", "TPS22917DBV", u121, footprint="Package_TO_SOT_SMD:SOT-23-6",
             ref_at=(u121[0] - 2.54, u121[1] - 10.16), val_at=(u121[0] + 5.08, u121[1] - 10.16))
    s.term(L, u121, "1", "3v3", length=5.08)
    s.term(L, u121, "3", "glabel", "RADIO_EN", length=7.62, shape="input")
    s.term(L, u121, "2", "gnd")
    s.term(L, u121, "6", "label", "RADIO_3V3", length=7.62)
    s.term(L, u121, "5", "label", "RADIO_QOD", length=7.62)
    s.term(L, u121, "4", "nc")
    two(s, "Device:R", "R121", "100", (88.9, 83.82), V, lab("RADIO_QOD"), FP_R0402,
        {"Note": "QOD resistor: the rail discharges when switched off"})
    two(s, "Device:R", "R120", "1M", (27.94, 83.82), glab("RADIO_EN", "input"), G, FP_R0402,
        {"Note": "holds the radio off while the processor starts or sleeps"})
    C("C120", "1uF", (40.64, 83.82), V3, note="at the switch's VIN")
    C("C121", "1uF", (101.6, 83.82), V, note="at the switch's VOUT")
    s.label("RADIO_3V3", (114.3, 78.74), 270)
    s.symbol("Connector:TestPoint", "TP120", "RADIO_3V3", (114.3, 78.74), footprint=FP_TP, in_bom=False,
             ref_at=(116.84, 76.2), val_at=(116.84, 73.66), hide_val=True)

    # --- I2C isolation: with RADIO_3V3 off, the shared bus (pulled up to +3V3) must not reach the chip's pins
    # (absolute maximum: VIO + 0.3 V). Two BSS138 pass gates, gates on RADIO_3V3, the chip's side pulled up to
    # RADIO_3V3 (the usual bidirectional MOSFET buffer): off, the gates are at 0 V and the body diodes point
    # away from the chip.
    Q = "Transistor_FET:BSS138"
    for ref, rr, bus, side, x in (("Q120", "R123", "I2C_SDA", "R_SDIO", 60.96), ("Q121", "R124", "I2C_SCL", "R_SCLK", 129.54)):
        q = (x, 132.08)
        s.symbol(Q, ref, "BSS138", q, rot=90, footprint=FP_SOT23,
                 ref_at=(q[0] - 3.81, q[1] - 8.89), val_at=(q[0] + 5.08, q[1] - 8.89))
        s.term(Q, q, "1", "label", "RADIO_3V3", rot=90, length=5.08)
        s.term(Q, q, "2", "label", side, rot=90, length=7.62)
        s.term(Q, q, "3", "glabel", bus, rot=90, length=7.62, shape="input" if bus == "I2C_SCL" else "bidirectional")
        two(s, "Device:R", rr, "10k", (x + 17.78, 152.4), V, lab(side), FP_R0402,
            {"Note": "pull-up on the radio's side of the gate"})

    # --- The receiver (data sheet section 2.2 and Table 13).
    X = "almanac:Si4732-A10"
    u = (215.9, 99.06)
    s.symbol(X, "U120", "Si4732-A10", u, props={"Note": "I2C address 0x11 (SEN low)"},
             ref_at=(u[0] - 10.16, u[1] - 19.05), val_at=(u[0] + 2.54, u[1] - 19.05))
    s.term(X, u, "14", "label", "RADIO_3V3", length=7.62)
    s.term(X, u, "15", "gnd")
    s.term(X, u, "7", "gnd")
    s.term(X, u, "9", "glabel", "RADIO_RST", length=7.62, shape="input")
    s.term(X, u, "10", "gnd", length=5.08)
    s.term(X, u, "11", "label", "R_SCLK", length=7.62)
    s.term(X, u, "12", "label", "R_SDIO", length=7.62)
    for n in ("4", "3", "5"):
        s.term(X, u, n, "nc")
    s.term(X, u, "13", "label", "R_XI", length=7.62)
    s.term(X, u, "2", "label", "R_XO", length=7.62)
    s.term(X, u, "1", "glabel", "RADIO_L", length=7.62, shape="output")
    s.term(X, u, "16", "glabel", "RADIO_R", length=7.62, shape="output")
    s.term(X, u, "6", "label", "R_FMI", length=7.62)
    s.term(X, u, "8", "label", "R_AMI", length=7.62)
    two(s, "Device:R", "R122", "100k", (165.1, 63.5), glab("RADIO_RST", "input"), G, FP_R0402,
        {"Note": "RST low while the rail comes up (>= 100 us after, Table 3 note 5) and while it goes down"})
    C("C122", "100nF", (241.3, 63.5), V, note="at VDD (C4)")
    C("C123", "22nF", (254.0, 63.5), V, note="at VDD (C1)")
    # 32.768 kHz crystal between RCLK and GPO3/DCLK (section 2.2, X1 with C5/C6; Table 10: CL 7-22 pF,
    # ESR under 50 kOhm... the FC-135 is 12.5 pF, so 18 pF each with about 3.5 pF of board).
    two(s, "Device:Crystal", "Y120", "32.768kHz", (198.12, 139.7), lab("R_XI"), lab("R_XO"),
        "Crystal:Crystal_SMD_3215-2Pin_3.2x1.5mm", {"Note": "12.5 pF, 20 ppm (Table 10 asks 50 ppm for SW)"}, rot=90)
    C("C124", "18pF", (185.42, 165.1), lab("R_XI"), note="C0G, crystal load")
    C("C125", "18pF", (210.82, 165.1), lab("R_XO"), note="C0G, crystal load")
    # FM: the headphone cable (FM_ANT from the jack, sheet 13) through C4 (AN383 Table 12: 100 pF).
    two(s, "Device:C", "C126", "100pF", (271.78, 132.08), glab("FM_ANT", "input"), lab("R_FMI"), FP_C0402,
        {"Note": "AN383 C4: blocks DC, passes FM; keep the trace short, no ground fill under it"})
    # AM: a ferrite loopstick (180-450 uH, AN383 section 8: Jiaxin SL4X30MW100T, 4 x 30 mm) through 470 nF.
    two(s, "Device:C", "C127", "470nF", (297.18, 132.08), lab("R_AMI"), lab("AM_ANT"), FP_C0402,
        {"Note": "AN383 Figure 25 C1: the loopstick's coupling"})
    j = (330.2, 162.56)
    s.symbol("Connector_Generic:Conn_01x02", "J120", "AM loopstick", j,
             footprint="Connector_JST:JST_SH_SM02B-SRSS-TB_1x02-1MP_P1.00mm_Horizontal",
             props={"Note": "ferrite loopstick 180-450 uH, Jiaxin SL4X30MW100T (AN383 Table 17), in its cradle below the "
                    "battery door, away from the Qi coil and switchers"},
             ref_at=(j[0] + 2.54, j[1] - 2.54), val_at=(j[0] + 2.54, j[1] + 5.08))
    s.term("Connector_Generic:Conn_01x02", j, "1", "label", "AM_ANT", length=7.62)
    s.term("Connector_Generic:Conn_01x02", j, "2", "gnd", length=5.08)

    s.text("Si4732-A10 (user, 2026-12-28): the Si4735-D60's SOIC-16 sibling, stocked by JLCPCB; same bands, RDS,\n"
           "commands (AN332) and address. Bus mode: GPO1 high and GPO2 low as RST rises select I2C; the chip's own\n"
           "pulls set them while RST is low, so both stay unconnected (section 4.19, Table 14), and SCLK must be high\n"
           "then (it is: R124). The driver asks for status, no interrupt pin. Audio on LOUT/ROUT into the codec's\n"
           "AIN1/AIN2 (sheet 13, 1 uF; load 10 kOhm minimum). Powerdown would still draw about 12 uA, so the rail is\n"
           "switched off instead (RADIO_EN), with RADIO_RST low first (Table 3 note 6).\n"
           "Layout (AN383): the chip near the jack and the loopstick, FMI and AMI short, no signals near the\n"
           "loopstick, nothing switching in the AM band near it (TPS63802, display bus, front light: see docs/radio.md).",
           (25.4, 223.52))
    return s

# ---------------------------------------------------------------------------------------------------

def blocks():
    return [
        ("02 Power and USB-C", "sheets/02_power.kicad_sch", block2),
        ("03 Display", "sheets/03_display.kicad_sch", block3),
        ("04 Clock", "sheets/04_clock.kicad_sch", lambda p, n: rev1(r0.block4(p, n), 4,
         "The RV-3032-C7 as Rev 0. Rev 1: INT (open drain, pulled up at the processor) goes to its own processor\n"
         "pin; CLKOUT (1 Hz) is the display's EXTCOMIN through 10k on sheet 3. About 20-32 h of time-keeping on\n"
         "the CPH3225A without the battery.")),
        ("05 Touch", "sheets/05_touch.kicad_sch", lambda p, n: rev1(r0.block5(p, n), 5,
         "The TSC2007 as Rev 0; PENIRQ to its own processor pin.")),
        ("06 Buttons", "sheets/06_buttons.kicad_sch", block6),
        ("07 Card", "sheets/07_card.kicad_sch", lambda p, n: rev1(r0.block7(p, n), 7,
         "The microSD card as Rev 0, on the shared SPI with the slot; SD_DET and SD_PWR_EN on processor pins.")),
        ("08 NFC", "sheets/08_nfc.kicad_sch", lambda p, n: rev1(r0.block8(p, n), 8,
         "The ST25R3916B as Rev 0. To add (hardware/rev1/README.md, docs/parts-proposals.md): clamps at the antenna\n"
         "sized from its swing next to the Qi coil, once measured on Rev 0. Rev 1: J7 is two gold pads; the NFC loop is\n"
         "on the battery door with the Qi coil, its tab's spring pins press on them (user 2026-12-28).", keep_text=True)),
        ("09 Infrared", "sheets/09_infrared.kicad_sch", lambda p, n: rev1(r0.block9(p, n), 9,
         "Remote-control IR and the TFDU4101-TR3 (side view) as Rev 0. Rev 1's receiver U14 is the TSOP75238TR, SMD side\n"
         "view, 3.0 mm tall (the TSOP38238 stands 8.3 mm; 5.2 mm above the board at the top edge): same pins, same\n"
         "filter.", keep_text=True)),
        ("10 Alerts", "sheets/10_sound.kicad_sch", lambda p, n: rev1(r0.block10(p, n, buzzer=False), 10,
         "Vibration motor and brightness wheel as Rev 0. No buzzer on Rev 1 (user, 2026-12-28): alerts sound through\n"
         "the speakers (sheet 13) and the coin motor on J8 shakes. Rev 1: the wheel RV1 is on the board, an Alps RK10J\n"
         "(10k, 14 mm knob) on the back, its knob 1 mm out of the left side at y 30 (rev1/mech.py); J11 not fitted.",
         keep_text=True)),
        ("11 Modules", "sheets/11_modules.kicad_sch", lambda p, n: rev1(r0.block11(p, n, pcm=True), 11,
         "The cartridge slot (on the slot board, hardware/slot) and its buffers as Rev 0; the final board's socket\n"
         "is the -S (30 u\" gold). Rev 1 (user 2026-12-31): call audio as PCM on pins 25-28 through U105, the module\n"
         "the clock's master (docs/expansion.md); the slot board already passes every pin through.", keep_text=True)),
        ("12 Qi", "sheets/12_qi.kicad_sch", block12),
        ("13 Sound", "sheets/13_sound.kicad_sch", block13),
        ("14 Radio", "sheets/14_radio.kicad_sch", block14),
    ]


def write_lib(signals):
    os.makedirs(os.path.join(HERE, "lib"), exist_ok=True)
    with open(os.path.join(HERE, "lib", "almanac.kicad_sym"), "w") as f:
        f.write('(kicad_symbol_lib\n  (version 20241209)\n  (generator "almanac_gen")\n'
                '  (generator_version "10.0")\n')
        for sym in (processor_standin(signals), r0.bq25185(), r0.tps63802(), tps610997(), r0.tps61160(),
                    r0.rv3032(), r0.st25r3916b(), r0.tfdu4101(), r0.lvc125(), tlv320aic3110(), t3902(), si4732(), bq51013c()):
            f.write(sym + "\n")
        f.write(")\n")
    with open(os.path.join(HERE, "sym-lib-table"), "w") as f:
        f.write('(sym_lib_table\n  (version 7)\n  (lib (name "almanac") (type "KiCad") '
                '(uri "${KIPRJMOD}/lib/almanac.kicad_sym") (options "") (descr "Almanac\'s own symbols"))\n)\n')
    with open(os.path.join(HERE, "fp-lib-table"), "w") as f:
        f.write('(fp_lib_table\n  (version 7)\n  (lib (name "almanac") (type "KiCad") '
                '(uri "${KIPRJMOD}/../rev0/almanac.pretty") (options "") (descr "Almanac\'s own footprints '
                '(rev0/footprints.py)"))\n)\n')


def main():
    os.makedirs(os.path.join(HERE, "sheets"), exist_ok=True)
    root = Sheet("root", PROJECT, "/" + ROOT_UUID, title="Almanac Rev 1 main board", page=1)
    root.uuid = ROOT_UUID
    root.date, root.rev = DATE, "0.1"
    root.comments = ["Step 1: the blocks that don't depend on the processor (hardware/rev1/README.md)", DRAFT]
    todo = [("01 Processor", "sheets/01_processor.kicad_sch", None)] + blocks()
    built, signals = {}, set()
    for i, (name, file, fn) in enumerate(todo):
        su = root.sheet(name, file, (30.48 + 50.8 * (i % 6), 38.1 + 30.48 * (i // 6)), (40.64, 20.32), str(i + 2))
        if fn:
            sh = fn("/" + ROOT_UUID + "/" + su, i + 2)
            built[file] = sh
            for it in sh.items:
                m = re.match(r'\(global_label "([^"]+)"', it)
                if m and m.group(1) not in NOT_PROCESSOR and not NOT_PROCESSOR_RE.match(m.group(1)):
                    signals.add(m.group(1))
        else:
            proc = ("/" + ROOT_UUID + "/" + su, i + 2)
    signals = sorted(signals - {"I2C_SDA", "I2C_SCL"}) + ["I2C_SDA", "I2C_SCL"]
    write_lib(signals)
    built["sheets/01_processor.kicad_sch"] = block1(*proc, signals)
    for file, sh in built.items():
        sh.write(os.path.join(HERE, file))
    root.text("Almanac Rev 1, step 1 (hardware/rev1/README.md): every block that doesn't depend on the processor.\n"
              "Sheet 1 is the processor's place, a stand-in until the chip is chosen. Rev 0's unchanged blocks are\n"
              "built by hardware/rev0/gen.py's own functions. Pin map: firmware/devices/rev1/pins.h, with the chip.",
              (30.48, 120.65))
    root.write(os.path.join(HERE, "rev1.kicad_sch"), root=True)
    pro = os.path.join(HERE, "rev1.kicad_pro")
    if not os.path.exists(pro):
        with open(pro, "w") as f:
            f.write('{\n  "meta": { "filename": "rev1.kicad_pro", "version": 3 },\n'
                    '  "sheets": [],\n  "text_variables": {}\n}\n')
    print(f"{len(signals)} processor signals:", " ".join(signals))


if __name__ == "__main__":
    main()
