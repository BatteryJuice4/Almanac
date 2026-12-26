# Releasing

How a public release of Almanac is made, prepared 2026-12-21 (the overnight plan, item 14). **The user decides when**;
nothing here has been tagged or published. The first release would be a **source release with simulator builds
and a firmware download for the Pimoroni Pico Plus 2 W**, all marked untested on the final hardware.

## Version numbers
| What | Scheme | Now |
|---|---|---|
| The OS (this repository) | `MAJOR.MINOR.PATCH`, tag `vX.Y.Z`. Stays **0.x** until it runs on its own board; MINOR for features, PATCH for fixes. `git describe` makes the firmware's version (Settings ▸ About), so a tagged build shows `v0.1.0` and later commits `v0.1.0-12-gabc1234` | untagged; first release **0.1.0** |
| The firmware's build number | `PDA_BUILD`: the commit count, or `-DPDA_BUILD=N`. Updates over Wi-Fi compare it (`os/fwupd.c`), and the boot ROM picks the slot with the higher one (`docs/firmware-update.md`) | 580 at this writing |
| The app interface (`pda.h`) | its own **revision** (added functions) and `PDA_API_VERSION` (breaking changes); `tools/compat.py --release` after each revision | revision 70 |
| Almanac Desktop, Studio, the Rust SDK, the Store | each its own `MAJOR.MINOR.PATCH` and tags, and each names the OS revision it pins (`os/`) | Desktop 0.1.0, Studio 0.8.0, Rust SDK 0.1.0, Store 0.1.0 |
| Card apps (`../Almanac-Apps`) | each app's `manifest` version | per app |

A **release set** is one OS tag plus the Desktop, Studio and SDK versions tested with it; the changelog names them.

## Checklist
1. **Tests:** `ctest --test-dir build-sim` all pass, in the 16 MB and 8 MB PSRAM profiles (`PDA_SIM_PSRAM=8`).
2. **Firmware:** builds for `rev0` (the default) and fits both update slots; report `arm-none-eabi-size` and the
   SRAM end (`docs/memory-audit.md`).
3. **API:** `tools/compat.py --release` committed for the current `pda.h` revision; the Rust SDK's bindings regenerated.
4. **Notices:** `tools/notices.py` (the ctest `tools.notices_up_to_date` checks it); `NOTICES.txt` goes beside every
   firmware download (BSD, MIT, Apache-2.0, MPL-2.0 and the cyw43/BTstack `LICENSE.RP` terms ask for it).
5. **Changelog:** move "Unreleased" in `CHANGELOG.md` under the new version, with the date and the release set.
6. **Tag** `vX.Y.Z` on `main`, then build the firmware again so it carries the tag (`build/pda.uf2`).
7. **Downloads:** `pda.uf2` (Pico Plus 2 W, 8 MB PSRAM layout), `pda.fwu` if signed updates are used
   (`tools/mkfwu.py`, the user's key: never in the repository), `NOTICES.txt`, and the source archive GitHub makes.
8. **Pages:** the SDK guide (`tools/docs.sh` → `build-docs/`) and the project page (`site/`), published where the
   user chooses.

## Before the first public release (the user's decisions)
- **When**, and whether firmware downloads are offered before the board has run them (the bare Pico Plus 2 W
  could be "works on the bench" first).
- **The name:** Almanac is kept (user, 2026-12-21). Still to do before announcing: the web address and a trademark search (`docs/licensing.md` §3).
- **Where:** the project gets **its own web address** (user, 2026-12-25; candidates and the first trademark look in
  `docs/decisions.md`); `site/` and `build-docs/` can still be served by GitHub Pages under that address.
- **Signing:** an update key for `.fwu` files, kept off this machine's repositories; and the Store's catalogue key.
- **The USB IDs:** the firmware uses Raspberry Pi's VID with the Pico SDK's PID, fine for development boards; a
  product needs its own PID (`docs/licensing.md`).
- What `docs/licensing.md` lists for **selling** (certification, logos, trademarks) is not needed for a source
  release, but the names of other projects used in apps (Home Assistant, Matrix, wallabag, Mastodon) are worth
  checking before announcing.

## Not yet done
- An **About ▸ Licenses** screen on the device showing `NOTICES.txt` (`docs/licensing.md` "Notices" asks for one
  before a sale).
- Changelogs and contributor guides in the other repositories (Desktop, Studio, Rust SDK, Apps, Store): the same
  shape as this repository's, when they are released.
