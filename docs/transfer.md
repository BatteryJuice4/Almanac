# SFTP: files between a computer and the card

A two-pane file manager in the spirit of FileZilla (user, 2026-12-21: "a filezilla style app for viewing and
downloading / uploading files between a computer and the SD card"). The app is `apps/transfer/`; it is called
**SFTP** in the launcher, because "Transfer" is already a translated word for a bank transfer (Expenses' payment
kinds, saved in English in expenses.csv) and a longer name is cut short under an icon.

## What it does
- **Sites** (`/flash/transfer.json`, `xfer_sites.c`): up to 16 computers, each a name, host, port (22), user name,
  an SSH key's name (Terminal > SSH Keys, `/flash/ssh/keys`) or none, and the folder to start in (empty: the home
  folder). The site popup at the top chooses one or opens **New Site...**; the Site menu edits or deletes it.
  Passwords and passphrases are **asked each time and never saved**. The file is in `os/backup.c`'s list
  (`sftp-sites.json` in a backup); it holds no secret.
- **Three tabs:** Card (the card's `/sd`), Computer (the computer's folder) and Queue. A popup under the tabs lists
  the folders above the one shown, to go back up; **Up** goes up one.
- **Upload / Download** queue the chosen file or folder: into the computer's folder shown, or into the card's
  folder shown. A folder goes with everything in it (the queue item lists it, then puts its contents after itself).
  An existing file asks Replace / All / Skip (to the card) or Replace / Cancel (to the computer). A download is
  written to `<name>.part` and renamed when complete, so a cut connection never leaves half a file under the real
  name.
- **The computer's side** also renames, deletes (a folder only when empty) and makes folders, from a held row or the
  File menu. The card's side makes folders; renaming and deleting there is Files' job.
- **Queue:** up to 256 items with their state (Waiting, a percentage, Done, Failed with why, Skipped, Cancelled).
  Cancel stops one; the one being sent is stopped by closing the session and connecting again (SFTP has no cheap way
  to abort a read in the middle). Clear Finished and Cancel All are in the Queue menu.
- **Security:** the first connection shows the computer's key fingerprint and asks; a changed key warns loudly. Keys
  trusted here and in Terminal share `/flash/ssh/known_hosts`.

## How it is built
- `os/ssh_util.c` holds what Terminal and SFTP share (moved out of `apps/terminal/term_ssh.c` on 2026-12-21): the
  libssh2 memory, sessions over `hal_net`, the known-hosts file, key login, fingerprints.
- `xfer_sftp.c` is one non-blocking SFTP session (libssh2's `sftp.c`, added to `firmware/libssh2.cmake`): connect,
  host key, log in (key, password or keyboard-interactive), then one job at a time (home folder, list, get, put,
  mkdir, rmdir, unlink, rename). Each wake does at most 48 steps and then asks to be woken again in 1 ms with the
  new `os_set_timeout_soon()`, so the screen keeps answering during a big transfer. Questions (trust, user name,
  password) are handed to the app and asked outside the session's steps.
- While a job runs the app holds the device awake (`os_app_busy`); idle, a keepalive goes every 60 s.
- Memory, all from the app heap (PSRAM): three lists of up to 1000 names (card, computer, scratch) and the queue,
  about 0.6 MB, plus libssh2's own allocations; nothing in SRAM.

## Not built (morning list 2026-12-21)
- FTP and FTPS: plain FTP sends the password in the clear; FTPS needs a second TLS connection per transfer. SFTP is
  in every Linux and macOS and in Windows' OpenSSH Server.
- Resuming a cut transfer, transfers both ways at once, comparing folders (sync).

## Testing
- `tests/ui/transfer.txt` (both themes, no computer): the card's folders, the site editor, a saved site, the queue,
  Connect without Wi-Fi.
- `tests/ssh/sftp_test.sh` (ctest `ssh.sftp`, skipped when `sshd` is missing): a real OpenSSH server with
  `internal-sftp` on a free port, key login; trusts the key, downloads a file and a folder, uploads a file and a
  folder, makes, renames and deletes on the computer, connects again; then compares every file byte for byte and
  checks that no `.part` file is left and the key went into known_hosts.
- Untested on hardware (Wi-Fi on the board, speed over the RM2).
