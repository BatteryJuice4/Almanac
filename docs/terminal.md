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
`head`, `tail`, `hexdump`, `cp`, `mv`, `rm`, `mkdir`, `rmdir`, `touch`, `echo`, `grep`,
`wc`, `sort`, `date`, `uptime`, `battery`, `wifi`, `mem`, `ver`, `clear`, `exit`. No `df`
yet (the HAL has no free-space call). A Lua prompt (`lua`) may come later.

It behaves like **fish** (user, 2026-12-08), but none of fish's code is used: fish is
GPL-2.0, and only its behaviour is followed (CLAUDE.md §9).

### Help while typing

- **Suggestions:** the rest of the newest earlier command that starts with what is typed
  (or of the only command a start can be) shows faint after the cursor: a dotted
  underline, blue in colour (the emulator's SGR 2, `VT_A_DIM`). → at the end of the line,
  Ctrl-F or End takes it. Paths are not suggested (that would read the card at every key).
- **Tab** completes the word before the cursor: a command (the shell's, the language's,
  the user's functions and scripts), an option (`ls -` lists `-l` with what it does) or
  a path. Several matches: their common start is added; if nothing more can be added
  they are listed in columns.
- **Colour:** a known command green, an unknown one red and underlined (so it shows in
  black and white too), quoted text yellow. The word after `if`, `while`, `and`, `or`,
  `not`, `else`, `;` and `|` is a command too.

### The language (`apps/terminal/term_lang.c`)

```fish
set names Ann Bo Cy          # variables are lists
echo $names[2] $names[-1]    # Bo Cy; ranges: $names[1..2]
echo "all: $names"           # in double quotes: joined with spaces; 'single' is literal
echo pre$names               # preAnn preBo preCy (fish's product)
set n (math 6 x 7)           # (command): its output, a line an element
if test $n -gt 40
    echo big
else if test $n -gt 10
    echo medium
else
    echo small
end
for f in *.md; echo $f; end  # wildcards: * and ? in a path's last part
while test $n -gt 0; set n (math $n - 10); end
function greet               # its arguments in $argv; set -l is local to it
    echo hello $argv[1]
end
cat list.txt | while read line; echo "[$line]"; end
seq 10 | grep 1 | count      # pipes between the shell's commands
echo done > log.txt; echo again >> log.txt
false; or echo failed; true && echo ok || echo not ok; not true
```

- **Commands of the language:** `set` (`-l -g -e -q`, alone lists the variables), `echo`
  (`-n -s`), `test` / `[` (`= != -eq -ne -lt -le -gt -ge -n -z -e -f -d -s ! -a -o`),
  `math` (`+ - * x / % ^`, brackets, `abs ceil floor round sqrt sin cos tan asin acos atan
  ln log log2 exp pi e`, `-s N` decimals; write `x` or quote `*`, which is a wildcard),
  `count`, `seq`, `string` (`length lower upper trim join split replace [-a] sub [-s -l]
  repeat [-n] match`), `read` (from a pipe), `grep` (text, not patterns: `-i -v -c -n
  -q`), `wc`, `sort` (`-r -n -u`), `head` / `tail` (`-n N`), `true`, `false`, `break`,
  `continue`, `return [N]`, `exit [N]`, `source FILE` (`.`), `functions` (`-e NAME`, or a
  body shown).
- **`$status`** is the last command's (0 is success; an unknown command is 127, a mistake
  in the text 2), **`$argv`** a function's or script's arguments, **`$PWD`** the folder.
- **Scripts:** a word with `/` or ending `.fish` runs that file; any other unknown name
  runs `/PDA/scripts/NAME.fish` if it is there (and is then coloured and completed as a
  command). A script has its own variables (as fish runs scripts apart); `source` runs a
  file in the caller's. `exit` in a script ends the script; typed, it starts a new session
  (variables and functions gone).
- **Typing a block:** a line that leaves a block, quote, bracket or pipe open shows `> `
  and waits for the rest; Ctrl-C drops it.
- **Errors** go to the screen even in a pipe; output into a pipe or `(command)` is at most
  16 KB (a note says if it was cut); `> FILE` writes straight to the file.
- **Limits** keep the device responsive (the shell runs in the UI task): 100,000
  commands for one line typed, 12 nested calls, scripts up to 16 KB, files read up to
  64 KB by `grep`, `sort`, `wc`, `head`, `tail` (the last 64 KB for `tail`). Memory:
  ~185 KB of the app heap (a 160 KB arena released after every command, 16 KB of
  variables, 8 KB of functions).
- **Not (yet):** brace expansion `{a,b}`, `~`, `switch`, `string` regular expressions,
  `$var[1]` assignment, background jobs, input redirection `<`, `2>`, interactive `read`.

## Serial

Through the **Maker / lab module** (product 0x0009, `docs/maker.md`; its ID names the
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

**libssh2 1.11.1** (BSD-3-Clause, the user's choice) on the firmware's mbedTLS 3.6, the
same code on the device and in the simulator (`apps/terminal/term_ssh.c`; build
`firmware/libssh2.cmake`, port `firmware/ssh/`).

- **No sockets:** libssh2 gets send/recv callbacks over `hal_net_*` and runs
  non-blocking; every EVT_NET takes the session one step further (handshake, host key,
  log in, channel, VT100 pty of the screen's size, shell, then data). Its default
  socket calls and `select()` are renamed to stubs that are never called.
- **Memory:** libssh2 allocates from mbedTLS's pool (its mbedTLS back end mixes the two
  allocators, so they must be one), with a small size table for realloc. The pool grew
  from 160 to 320 KB of PSRAM and is now locked with mutexes (`MBEDTLS_THREADING_ALT`,
  `port/rp2350/net/threading_alt.h`), because Mail's TLS runs on the network task and SSH on
  the UI task. A mutex that was never set up counts as one-user (libssh2 skips
  `mbedtls_rsa_init()`).
- **Questions in the terminal**, like OpenSSH's, not dialogs: "Trust it (yes/no)?" for
  a new host key (shown as `SHA256:...`), a warning and the same question when a saved key
  changed, `login as:` when the host has no user, `user@host's password:` (not echoed;
  three tries), and a key's passphrase. Ctrl+C cancels. Host keys:
  `/flash/ssh/known_hosts`, lines `host port SHA256:base64`.
- **Logging in:** the host's key first (if the server offers `publickey`), then password,
  then keyboard-interactive (its hidden questions get the typed password). Passwords are
  never saved and are wiped after use.
- **Algorithms** (what the mbedTLS back end has): key exchange ECDH nistp256/384/521 and
  Diffie-Hellman groups 14/16/18 and group exchange; host keys ECDSA and RSA
  (rsa-sha2-256/512); ciphers chacha20-poly1305 and AES-CTR. **Not:** Ed25519 keys,
  curve25519 and post-quantum key exchange (OpenSSH 10 warns about this but accepts it).

- **Keepalives:** once logged in, a `keepalive@libssh2.org` request every 60 s that the
  server must answer (the app's timer, `os_set_timeout`), so routers keep an idle
  session; nothing heard from the server for 190 s ends it ("The server stopped
  answering"), like OpenSSH's `ServerAliveInterval 60` / `ServerAliveCountMax 3`.
  libssh2's `time()` is our seconds since start (`firmware/ssh/ssh_port.c`), so setting
  the clock never upsets it. `sshd_test.sh` checks sshd sees them.

### SSH keys

Connection ▸ SSH Keys... (`apps/terminal/term_keys.c`) lists the keys in
`/flash/ssh/keys/` (`NAME` the private key, `NAME.pub` OpenSSH's public line):

- **New** makes an ECDSA P-256 key on the Almanac (mbedTLS); the private half never
  leaves it, the public half is also written to the card as `PDA/ssh/NAME.pub` to add
  to the server's `~/.ssh/authorized_keys`.
- **Import** copies a key from the card's `PDA/ssh/` (files starting `-----BEGIN`), with
  its `.pub` if present, then offers to delete the private key from the card. ECDSA keys
  (PEM or OpenSSH format) need their `.pub` (the back end cannot work out an ECDSA
  public key); RSA keys must be PEM (`ssh-keygen -p -m PEM -f KEY`).
- **Delete** removes both files. The host editor's **Key** popup (SSH only) chooses one,
  saved as the host's `"key"` in `/flash/term.json`.

### Testing

`tests/ui/sshkeys.txt` (screens, no network) and `tests/ssh/sshd_test.sh` (ctest
`ssh.sshd`): its own OpenSSH server on 127.0.0.1 (key logins only, so it runs as any
user), a key made on the device and an imported RSA key, logging in with each, the host
key remembered. Skipped where sshd is missing. Scripts wait for real servers with
`term await WORDS` (up to 20 s of real time).

## Status

Step 1 done in the simulator (2026-12-05): `os/vt.c` (`tests/unit/test_vt.c`), the `term`
font, `apps/terminal` (Local and Serial), `sim/serial_fake.c`, `tests/ui/terminal.txt`.
Serial is untested on hardware (no Maker module yet). The session is not kept when the
app closes (its memory is the app heap's): Local starts again, Serial reopens.

Step 2 done in the simulator (2026-12-05): `os/telnet.c` (`tests/unit/test_telnet.c`),
`apps/terminal/term_hosts.c` and `term_net.c`, `sim/telnet_fake.c`, `tests/ui/telnet.txt`.
Untested on hardware and against real servers. A Remote session ends when the app
closes. Firmware: +10 KB flash, +1.5 KB static SRAM.

Step 3 done in the simulator (2026-12-05): SSH with libssh2 (`term_ssh.c`), SSH keys
(`term_keys.c`), tested against OpenSSH 10 on this PC. Untested on hardware (speed of
the key exchange and signing on the RP2350, the pool's use). Firmware: +119 KB flash,
+2.3 KB static SRAM; the PSRAM network pool 160 → 320 KB. Keepalives added the same day (below). Not yet: Ed25519.

The fish-like local shell done in the simulator (2026-12-10): suggestions, Tab lists and
colours (`term_shell.c`, faint text in `os/vt.c`; `tests/ui/termfish.txt`), and the
language (`term_lang.c`, `tests/unit/test_tshell.c`, also run with AddressSanitizer and
UBSan). Firmware: static SRAM +24 bytes. Untested on hardware: speed of long scripts
on the RP2350.

## Build order

1. `os/vt.c` + `tests/unit/test_vt.c`; the `term` font; the app with Local and Serial;
   the simulator's fake serial module; `tests/ui/terminal.txt` (mono and colour).
2. Telnet (`os/telnet.c`, `apps/terminal/term_net.c`) and the host list
   (`term_hosts.c`); tested against a fake Telnet server in the simulator.
3. SSH with libssh2 and SSH keys; tested against a local OpenSSH server.
