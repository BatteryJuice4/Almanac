#!/usr/bin/env python3
"""tools/device.py: every device's folder is right, the parts' lists say what the parts use, new
devices come out right, and the usual mistakes are found."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TOOL = [sys.executable, str(ROOT / "tools" / "device.py")]


def run(*args, want=0):
    r = subprocess.run([*TOOL, *map(str, args)], capture_output=True, text=True, stdin=subprocess.DEVNULL)
    out = r.stdout + r.stderr
    assert r.returncode == want, f"{args}: {r.returncode}, wanted {want}\n{out}"
    return out


def change(path, *pairs):
    s = path.read_text()
    for a, b in pairs:
        assert re.search(a, s, re.M), f"{a} is not in {path}"
        s = re.sub(a, b, s, count=1, flags=re.M)
    path.write_text(s)


run("check", "--self-test")
assert "PIN_SD_SCK (card_sd)" in run("show", "rev0")
assert "keys_gpio" in run("parts")

with tempfile.TemporaryDirectory() as t:
    small, big = Path(t) / "small", Path(t) / "big"
    run("new", small, "--chip", "rp2350", "--parts", "card_sd,usb_tinyusb,keys_gpio", "--keys", "power,up")
    assert "X(" in (small / "pins.h").read_text()
    everything = ("lcd_sharp,touch_tsc2007,clock_rv3032,keys_tca8418,power_bq25185,light_pwm,wheel_adc,"
                  "nfc_st25r3916,modules_conn,card_sd,ir_pio,irda_pio,usb_tinyusb,radio_cyw43,native_arm")
    run("new", big, "--chip", "rp2350", "--parts", everything)
    run("new", big, "--chip", "rp2350", "--parts", "card_sd", want=2)  # never over another
    run("new", Path(t) / "none", "--chip", "rp2350", "--parts", "card_xyz", want=2)
    line = run("run", "--dry-run", big, "--app", "memo")
    assert "--panel 240x320@284" in line and "--without" not in line and line.endswith("--app memo\n"), line
    line = run("run", "--dry-run", small)
    assert "nfc" in line and "card" not in line.partition("--without")[2], line

    def broken(pairs, says, file="pins.h", of=big):
        path = of / file
        kept = path.read_text()
        change(path, *pairs)
        out = run("check", of, want=1)
        assert says in out, f"{says!r} is not in:\n{out}"
        path.write_text(kept)
        run("check", of)

    sck = re.search(r"PIN_SD_SCK +(\d+)", (big / "pins.h").read_text())[1]
    broken([(r"(PIN_LCD_DISP +)\d+", rf"\g<1>{sck}")], "used twice")
    broken([(r"(PIN_LCD_DISP +)\d+", r"\g<1>24")], "taken: the radio")
    broken([(r"(PIN_LCD_DISP +)\d+", r"\g<1>60")], "has pins 0 to 47")
    broken([(r"(PIN_SD_SCK +)\d+", r"\g<1>35")], "can't be spi0.sck")
    broken([(r"(PIN_BATT_ADC +)\d+", r"\g<1>35")], "can't be adc")
    broken([(r"(PIN_NFC_INST +)\d+", r"\g<1>0")], "both use spi0")
    broken([(r"^#define PIN_SD_PWR.*\n", "")], "pins.h has no PIN_SD_PWR")
    broken([(r"(I2C_ADDR_TSC2007 +)\w+", r"\g<1>0x51")], "two I2C addresses")
    broken([(r"(TCA_VBUS_DET +)\d+", r"\g<1>0")], "button matrix")
    broken([(r"^#define PIN_SD_DET.*\n", "")], "PDA_SD_NO_DETECT")
    broken([("card_sd ", "card_ds ")], "no part called 'card_ds'", "device.cmake")
    broken([("keys_tca8418 .*\n", "\n")], "put keys_tca8418 before it", "device.cmake")
    broken([("keys_gpio ", "parts_serial ")], "needs a device.c", "device.cmake", small)
    # a card with no switch in its socket
    change(big / "pins.h", (r"^#define PIN_SD_DET.*\n", "#define PDA_SD_NO_DETECT\n"))
    run("check", big)
print("device.py: good")
