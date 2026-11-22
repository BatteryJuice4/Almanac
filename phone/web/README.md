# Pico PDA Sync page (Web Bluetooth)

`index.html` syncs a Pico PDA with Chrome over Bluetooth LE, using the PDA Link protocol
(`docs/link.md`, code in `pdalink.js`). It sets the PDA's clock, sends it a note, and lists,
shows, adds, replaces, deletes and downloads memos, contacts, events and to-dos.

## Use it

Web Bluetooth needs Chrome (Android, Windows, macOS, ChromeOS, or Linux with the
`#enable-experimental-web-platform-features` flag) and a secure address:

- On a computer: `python3 -m http.server 8000` in this folder, then open
  <http://localhost:8000/>.
- On an Android phone: the page must come from an `https://` address (any static host),
  or from the computer through `chrome://inspect` port forwarding to `localhost`.

The first time, open **Settings ▸ Bluetooth ▸ Pair Phone** on the PDA, tap **Connect…**
on the page, pick the PDA, and type the number the PDA shows when Chrome asks.

## Test

`ctest --test-dir build-sim -R web.pdalink` (needs Node.js) runs `pdalink.js` against the
simulator through its TCP bridge (`tests/web/link_test.mjs`). Web Bluetooth itself needs
real hardware.
