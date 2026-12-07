# Expansion modules

Revision 7 lets an app talk to the module plugged into the expansion connector itself:
read what it is, send and receive on its serial port, and talk to the chips on its I2C.
Someone who makes a module can ship its app as a package; the module's ID can even name
the app, so it opens when the module is plugged in. The Maker module (four analog inputs,
eight I/O pins, a serial port) has no driver in the system at all: its app, **Meter**
(`sdk/examples/meter.pda`), drives its chips in Lua.

<div class="shots">
<figure><img class="shot" src="img/module-volts.png" alt="Meter's four inputs"><figcaption>Meter: the four inputs</figcaption></figure>
<figure><img class="shot" src="img/module-pins.png" alt="Meter's pins"><figcaption>and the eight pins</figcaption></figure>
</div>

## Which module is it?

`pda.module()` describes the module (or gives `nil`): its `vendor` and `product` numbers,
its `name`, its serial `baud` rate, whether it is `powered`. Check the numbers before
talking to it: any module can be plugged in. `pda.module_data()` gives the 186 bytes of
its ID that belong to its maker: Meter finds the chips' addresses, each input's divider
and its label there.

```lua
{{#include ../../examples/meter.pda/maker.lua:find}}
```

## Talking to its chips

`pda.i2c(addr, tx, nrx)` writes the bytes in the string `tx`, then reads `nrx` bytes and
returns them as a string; `nil` and a reason if the chip did not answer. The addresses of
the device's own chips (0x34, 0x48, 0x50, 0x51) are refused. Most chips are driven by
writing a register number, then reading or writing its value; Lua's `string.char` and
`string.byte` pack and unpack them. Meter's analog-to-digital converter, an ADS1115:

```lua
{{#include ../../examples/meter.pda/maker.lua:adc}}
```

Don't wait for a chip in a loop: the app would stop responding, and it uses battery.
Meter starts a conversion on one timer tick and reads it on the next.

## Its serial port

`pda.uart_write(s)` sends, `pda.uart_read()` returns what has arrived (`""` when nothing
has). `pda.uart_open(baud)` changes the speed; it goes back to the module's own when your
app stops. The serial port of a module the system drives itself (the Meshtastic radio, the
GPS module, the keyboard sled, the fingerprint reader) is not yours: the calls give
`nil, "busy"`.

## News from the module

The `module(what)` function of your app hears about it: `"ready"` when a module has been
identified and powered, `"removed"` when it is taken out, `"int"` when it pulls its
interrupt line, and `"data"` when bytes arrive on its serial port (read them all; the next
`"data"` comes only after). Meter's I/O chip pulls the interrupt line when an input pin
changes:

```lua
{{#include ../../examples/meter.pda/main.lua:module}}
```

Some modules are powered only while their own app runs (a camera uses a lot of current).
If yours talks to such a module, the first `pda.i2c` or `pda.uart_*` call powers it until
your app stops, and `module("ready")` follows once it is on.

In the simulator, `exp insert maker` plugs in a Maker module, and `maker volts`,
`maker pin` set its inputs ([Testing your app](testing.md); the commands are in
`sim/README.md`).
