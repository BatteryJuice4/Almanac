# Terminal

A terminal app for Almanac (user, 2026-12-05): a VT100/xterm-style screen that talks to
one of four things:

| Connection | What it is | Step |
|---|---|---|
| **Local** | A command line on the Almanac itself: files on the card, device status | 1 |
| **Serial** | The expansion connector's UART, through a module (below) | 1 |
| **Telnet** | Plain remote login over Wi-Fi (old gear, BBSes, MUDs; unencrypted) | 2 |
| **SSH** | Secure remote login over Wi-Fi | 3 |

User's choices (2026-12-05): all four; the width switchable in the app; the shared
terminal plus serial and local first, Telnet and SSH on top.

## The screen

- Title bar "Terminal" with the connection's name; below it the terminal; at the bottom
  a **key row**: `Ctrl` (sticky: the next key is sent as a control key), `Esc`, `Tab`,
  `↑ ↓ ← →`, `Kbd` (the on-screen keyboard). Typing comes from the writing area, the
  on-screen keyboard and a Bluetooth keyboard (EVT_CHAR); the hardware arrows send arrow
  keys too.
- **Widths** (View menu, saved as `term.cols`):

  | View | Cell | Columns × rows (240 × 208 terminal area) | Font |
  |---|---|---|---|
  | Large | 6 × 11 | 40 × 18 | `small` (glyphs ≤ 5 px wide, centred) |
  | Medium (default) | 4 × 8 | 60 × 26 | new `term` font, 3 × 5 capitals |
  | Small | 3 × 8 | 80 × 26 | the same `term` font with no gap between letters: very small |

  (The question asked offered "53 columns"; a 4-pixel cell gives 60.) On a bigger panel
  the terminal grows to fill its area (`UI_A_FILL`) and gets more rows and columns.
- **Colours** (View ▸ Colors..., user 2026-12-05): text and background, any of the panel's
  8 colours on a colour screen, black or white on a mono one (white on black for the
  4.4" panel); a preview; saved as `term.fg` / `term.bg`. A colour chosen on a colour
  screen shows as white (white, yellow, cyan, green) or black on a mono one.
- **Scrollback:** 1,000 lines on the app heap (PSRAM); drag the stylus up and down on
  the terminal to look back, any key returns to the bottom.
- **Mono first:** bold is drawn bold (doubled), reverse video and underline are kept;
  ANSI colours show in the colour theme on a colour panel and are ignored in mono.
- Not in v1: a clipboard (the OS has none yet), mouse reporting, double-width lines,
  Unicode beyond ASCII (UTF-8 is decoded; box drawing becomes `+ - |`, the rest `?`).

## The emulator (`os/vt.c`)

No UI or HAL code, so it is unit-tested on the PC (`tests/unit/test_vt.c`). A grid of
cells (character + attributes), the cursor, a scroll region, the alternate screen, and a
scrollback ring. It understands what shells, `top`, `vi`, `nano`, `less` and router
consoles send: C0 controls (BEL, BS, HT, LF, VT, FF, CR), ESC 7/8, ESC D/E/M, ESC c, the
DEC line-drawing set (ESC ( 0), and CSI sequences: cursor moves (A B C D E F G H d f),
erase (J K X), insert/delete (@ P L M), scroll (S T), scroll region (r), SGR (bold,
underline, reverse, colours), modes (?1 application cursor keys, ?7 autowrap, ?25 cursor,
?47/?1047/?1049 alternate screen, 4 insert), and replies to DSR (5n, 6n) and DA (c).
`TERM=vt100` for Telnet and SSH (`xterm` once tested against real programs). Keys go
out through `vt_key()` (arrows as `ESC [ A` or `ESC O A`, Enter as CR, Backspace as DEL).

## Local command line

Runs in the app (`apps/terminal/term_shell.c`), with line editing (← → Backspace) and a
history (↑ ↓). Only the **card** (`/sd`): the internal flash holds the Wi-Fi and mail
passwords, so it is not reachable from here. Commands: `help`, `ls`, `cd`, `pwd`, `cat`,
`head`, `hexdump`, `cp`, `mv`, `rm`, `mkdir`, `rmdir`, `touch`, `echo` (with `>` and `>>`),
`date`,
`uptime`, `battery`, `wifi`, `mem`, `ver`, `clear`, `exit`. No `df` yet (the HAL has
no free-space call). A Lua prompt (`lua`) may come later.

## Serial

Through the **Maker / lab module** (product 0x0009, `docs/modules.md` §8; its ID names the
app `terminal`): its level-shifted UART on the expansion connector's GP0/GP1. The UART is
opened by `os/exp.c` at the module's speed when it is plugged in; the Serial Settings
dialog reopens it at the user's speed (1200 to 921,600 baud, 8N1), with the Enter key's
bytes (CR, LF, CR LF) and local echo. Saved as `term.baud`, `term.eol`, `term.echo`.
The Almanac's USB-C is device-only, so a USB-serial adapter cannot be plugged into it.
The simulator's fake (`sim/serial_fake.c`, `exp insert maker`) answers like a small
router console so scripts can test it. Plugging the module in opens the Terminal on Serial;
taking it out leaves the Terminal open (`OS_APP_MODULE_OPTIONAL`: Local still works),
with a note on the screen.

## Telnet (step 2)

Connection ▸ Remote... (or "Remote" in the title bar's popup) opens the **Hosts** list:
Connect, New, Edit, Cancel. The host editor has Name, Type (Telnet or SSH; changing it
switches the port between 23 and 22 unless one was typed), Host, Port, User (SSH only),
and Delete. While connected the title bar shows the host's name.

- **Protocol** (`os/telnet.c`, no UI or network code; `tests/unit/test_telnet.c`):
  RFC 854 over `hal_net_*` with no TLS. We offer DO SUPPRESS-GO-AHEAD, WILL TERMINAL-TYPE
  (answering `VT100`, RFC 1091) and WILL NAWS (window size, RFC 1073; sent again when the
  view changes the columns or rows). The server's ECHO is accepted; without it the
  Terminal shows what is typed itself. Everything else is refused, and only state changes
  are answered (no negotiation loops). Data: IAC IAC is 0xFF, CR NUL a bare CR; on the
  way out 0xFF is doubled, a lone CR gets a NUL, Enter is CR LF.
- **Session** (`apps/terminal/term_net.c`): one at a time; bytes the connection cannot
  take yet wait in a 1 KB buffer (app heap). When the server closes, or Wi-Fi is off,
  Enter connects to the same host again.
- **Hosts** (`apps/terminal/term_hosts.c`): `/flash/term.json`, up to 16:
  `{"hosts":[{"name","type":"telnet"|"ssh","host","port","user","key"}],
  "telnet_warned":bool}`. In internal flash, not on the card. No passwords are saved.
- **Warning**: before the first Telnet connection, an alert says it is not encrypted;
  "Connect" remembers it (`telnet_warned`). The editor says it too.
- **Simulator**: connections to `bbs.test` port 23 go to a small bulletin board
  (`sim/telnet_fake.c`) that negotiates like a real server, asks for a login and a hidden
  password, and answers `who`, `colors`, `quit`. Wi-Fi must be joined first.

## SSH (step 3)

Needs an SSH client library (decide with the user before starting; `docs/licensing.md`).
Candidates: **libssh2** (BSD-3-Clause, has an mbedTLS back end, which the firmware
already ships for Mail), **Dropbear**'s client (MIT, its own crypto). libssh and wolfSSH
are LGPL / GPL: no. To check: memory per connection, Ed25519 host and user keys (libssh2's
mbedTLS back end may lack them), keyboard-interactive login. Host keys remembered on the
card's first connection (`known_hosts`-style, in `/flash`), passwords and user keys in
`/flash/term.json`, never on the card.

## Status

Step 1 done in the simulator (2026-12-05): `os/vt.c` (`tests/unit/test_vt.c`), the `term`
font, `apps/terminal` (Local and Serial), `sim/serial_fake.c`, `tests/ui/terminal.txt`.
Serial is untested on hardware (no Maker module yet). The session is not kept when the
app closes (its memory is the app heap's): Local starts again, Serial reopens.

Step 2 done in the simulator (2026-12-05): `os/telnet.c` (`tests/unit/test_telnet.c`),
`apps/terminal/term_hosts.c` and `term_net.c`, `sim/telnet_fake.c`, `tests/ui/telnet.txt`.
Untested on hardware and against real servers. A Remote session ends when the app
closes. Firmware: +10 KB flash, +1.5 KB static SRAM.

## Build order

1. `os/vt.c` + `tests/unit/test_vt.c`; the `term` font; the app with Local and Serial;
   the simulator's fake serial module; `tests/ui/terminal.txt` (mono and colour).
2. Telnet (`os/telnet.c`, `apps/terminal/term_net.c`) and the host list
   (`term_hosts.c`); tested against a fake Telnet server in the simulator.
3. SSH, after the library choice.
