# The app store (plan, 2026-12-10)

Choices made by the user on 2026-12-10 (`docs/decisions.md`):

- **Our own web server**, hosted online eventually, with a **website** for browsing on a
  computer. The device pulls the catalog from it and checks for updates.
- **More sources:** the user can add other people's servers and sites, and **GitHub
  repositories**.
- **Signed catalogs:** the device trusts a package because its SHA-256 is in a catalog
  signed by the source's key.
- **Open publishing, free only:** any author publishes, and an app goes live as soon as
  the package checks pass. No human review. Later: **paid apps**, and **plugins** for
  apps, the OS, Almanac Studio and Almanac Desktop. The formats below leave room for
  both.
- **One-file packages** (a `.pda` zip) and a **Store app built into the firmware**.

Second round, the same day: the server in **Rust**, in a new repository
**`../Almanac-Store`** (the OS pinned as `os/`), and the package format below **as
planned** (4 MB unpacked). Still open: the website's address and hosting.

## The parts

| Part | Where | What |
|---|---|---|
| Package format | this repo, `os/pkgzip.c` | A `.pda` file is a zip of the package folder. Installed from the Store, from a `.pda` file copied to `PDA/apps/`, by Desktop, or by a QR code |
| Signatures | this repo, `os/ed25519.c` | Ed25519 verification (RFC 8032), our own code; mbedTLS 3.6 has no Ed25519 |
| Store app | this repo, `apps/store` (built in) | Browse, search, an app's page, Install / Update / Remove, Updates, Sources |
| Static source tool | server repo, `almanac-store build` | Turns a folder of `.pda` files into a signed source anyone can host (GitHub Pages, a repo, any web server) |
| Server + website | `../Almanac-Store` (Rust) | Author accounts, uploads, package checks, the signed catalog, web pages |
| Desktop / Studio | their repos, later | Studio: **Publish**. Desktop: browse and install to the card |

## Sources

A **source** is a base URL plus an Ed25519 public key, served as static files:

```
<base>/index.json       the catalog: every app's short entry (below)
<base>/index.sig        Ed25519 signature of index.json's bytes (64 bytes)
<base>/apps/<id>.json   an app's page: description, screenshots, changes
<base>/pkg/<id>.<version>.pda
<base>/icons/<id>.pbm
```

The server writes these files itself, so a plain web host can serve a source too. That
covers both kinds of extra source:

- **Another server or site:** the user types its address (or scans an `ALMANAC:` QR
  code with `SRC` and `KEY`; the keys are reserved in `docs/qr.md`).
- **A GitHub repository:** `github.com/OWNER/REPO` is read from
  `https://raw.githubusercontent.com/OWNER/REPO/HEAD/almanac/`, a folder that
  `almanac-store build` makes. Releases could hold the `.pda` files instead (the catalog
  just points at their URLs).

**Keys.** The official store's key is built into the firmware. A source the user adds
shows its key's fingerprint (eight groups of four letters) when it is added, and the key
is pinned from then on, like SSH's known hosts. A catalog may name a next key, signed by
the current one, so a source can move to a new key. An unsigned source is refused.

**Which source an app came from** is remembered on the card, in
`PDA/apps/.origins.json` (`{"origins": {"<id>": "<url>"}}`; the device's Store and Almanac
Desktop both keep it; on flash in `/flash/store.json` before 2026-12-10). Updates come only
from that source unless the user moves the app to another one, so one source can't
replace another's app with the same id.

## The catalog (`index.json`)

Kept small: the device reads it whole (in PSRAM), about 300 bytes an app.

```json
{"store": 1, "name": "Almanac Store", "updated": "2026-12-10T12:00:00Z",
 "next_key": null,
 "apps": [
  {"id": "bible", "kind": "app", "name": "Bible", "names": {"de": "Bibel"},
   "version": "1.2", "api": 1, "revision": 36, "author": "BatteryJuice4",
   "summary": "Translations on the card, search, plans",
   "categories": ["Reading"], "languages": ["en"],
   "needs": ["net"], "size": 412345,
   "sha256": "…", "page_sha256": "…", "icon_sha256": "…",
   "price": 0, "updated": "2026-12-10"}
 ]}
```

- `kind` is `"app"` for now. Later `"plugin"` with `"for": "os" | "studio" | "desktop"
  | "app:<id>"`. A device skips kinds it doesn't know.
- `price` is always 0 for now. When paid apps come: bought on the website, and a
  **licence**, a small file signed by the store that names the app and the buyer's
  account, goes on the card. The OS checks it before starting the app. Not built yet.
- `api` is `pda.h`'s major version (the manifest's), `revision` the lowest `pda.h`
  revision the app needs (optional). The Store shows apps the device can't run as "needs
  a system update".
- The app's page, its icon and the package are checked against the SHA-256 sums in the
  signed index, so none of them needs its own signature.

## The package (`.pda` file)

- A zip (stored or deflated; the OS already has `os/zip.c` and
  `os/inflate.c`) whose root holds the package folder's files: `manifest.json`,
  `main.lua` or `app.bin`, `icon.pbm`, `lang/*.txt`, the app's own files. Nothing
  outside the root (no `..`, no absolute names), at most 4 MB unpacked.
- **Installing:** checked against the catalog's SHA-256, unpacked into
  `PDA/apps/.new-<id>/`, its manifest read with the device's own rules (`pkg.c`), then
  swapped for the old version by renaming. A failure leaves the old version in place.
  The app's data in `PDA/appdata/<id>/` is never touched.
- **Copied by hand:** a `.pda` file put in `PDA/apps/` is installed at the next start,
  with no signature to check. That matches copying a folder there today.

## Publishing (the server)

- **Author accounts** (email and password on the website, with API tokens for Studio's
  Publish button). The first account to publish an id owns it, and only its owner can
  publish new versions.
- **Package checks** before an app goes live: the zip's rules above; the manifest by
  `pkg.c` itself (a host tool built from this repo's shared sources, like Studio's Check
  Package); Lua files compile; `app.bin` loads (`os/native_bin.c`); the version is higher
  than the last; the size limits; the permissions it asks for are shown on its page.
- If all pass, the server rebuilds `index.json`, signs it, and the app is live. Abuse
  (malware, someone else's work) is handled by removing it and the author. There is no
  review step, so the device's own limits (the sandbox, permissions asked once) are what
  protect the user.
- Written in **Rust** (axum + SQLite, one program with the web pages rendered on the
  server; `pkg.c` built through the `cc` crate).

## The Store app (on the device)

- **Browse:** categories (the launcher's standard ones), search, the newest; each row
  shows the icon, name, summary and "Installed" / "Update".
- **An app's page:** the description, author, version, size, languages, the permissions
  it asks for (network, records, tracks), and Install / Update / Remove / Open.
- **Updates:** checks every source and offers Update All. An optional background check
  (Settings ▸ Apps) runs once a day while Wi-Fi is on, through `os/bgwake.c`, and posts a
  notification.
- **Sources:** list, add (address, or a QR code), remove, show the key's fingerprint.
- **Cache:** the indexes and icons go in `PDA/.cache/store/` and are refreshed when the
  Store opens.
- Uses `os/http.c` (HTTPS, gzip). No change to `pda.h`: card apps don't need the store.

## Built so far

- **Step 1, the OS side (2026-12-10, simulator):** `os/pkgzip.c` (rules, unpack into
  `PDA/apps/.incoming`, `pkg_swap_in` shared with beamed apps), hand-copied `.pda` files
  installed at each scan (`pkg_set_scan_hook`), `tools/mkpda.py`; tests
  `tests/unit/test_pkgzip.c`, `tests/ui/pkgfile.txt` (script commands `copydir` of a
  file, `nofile`). `cargo pda pack` (the Rust SDK; `--sim` adds the simulator's `.so`
  for tests) and Studio's Project ▸ Make Package File... write `.pda` files (2026-12-10).
  Step 1 is done.
- **Step 2 (2026-12-10):** `os/sha512.c` and `os/ed25519.c` (checking only, our own code;
  `tests/unit/test_ed25519.c` against vectors from Python's cryptography/OpenSSL,
  `tools/mked25519vec.py`), the catalog reader `os/store_idx.c` (`tests/unit/test_store_idx.c`;
  the catalog gained an optional `"revision"`), and the new repository
  `../Almanac-Store` (on GitHub, public, since 2026-12-10): `almanac-store keygen | build | verify`
  (`store-core`: the device's package rules, the index, ed25519-dalek signatures). The
  device's checker accepts the tool's signatures. Summaries and descriptions come from an
  `<id>.md` beside each package (no manifest change). Key fingerprints: SHA-256's first 16
  bytes as eight groups of four consonants.
  Packages in the catalog are named `<id>.<version>.pda` (ids have no dots).
- **Step 3, the Store app (2026-12-10, simulator):** `apps/store` (category System): the
  list of every source's apps (Installed, Update, "needs update"), Refresh,
  Updates, an app's page (its description fetched and checked against the index's
  `page_sha256`), Install / Update / Open / Remove, Sources (Add... fetches the source's
  `key.pub`, shows its fingerprint and asks before trusting it; Remove). The service
  `os/store.c`: sources and each installed app's origin in `/flash/store.json` (memory
  lent by the app: no static SRAM), downloads into memory or straight to a file with
  their SHA-256 (`http_opts_t.sink`, new). Each source's index and signature are kept in
  `PDA/.cache/store/` and checked again when read; a list its key didn't sign is refused
  and the last good one kept. Updates come only from the app's own source. A package
  goes to `PDA/.cache/store/download.pda`, its size and SHA-256 must match the signed
  index, then `pkgzip_install`. `almanac-store build` now writes `key.pub`. The progress
  box gained `ui_progress_draw` / `ui_progress_cancelled` (no events taken, for work
  that comes in events). GitHub repositories as sources: `github.com/OWNER/REPO` means
  its `almanac/` folder on raw.githubusercontent.com. Tests `tests/unit/test_appstore.c`,
  `tests/ui/store.txt` (a test source made by `tools/mkstoretest.sh` with a test key,
  served by the new script command `web serve-dir`). Not yet: icons in the list, search,
  checking for updates in the background, a QR code for adding a source.
- **Step 4, the server and website (2026-12-10, on this PC):** `almanac-server` in
  `../Almanac-Store/server` (axum, SQLite with `rusqlite`, Argon2id passwords, pages made
  on the server with no scripts, Markdown descriptions made safe by `pulldown-cmark`).
  `init` makes the database and the store's key; `serve` runs the website, the API and
  the source. **The source is the site's root** (`/index.json`, `/key.pub`, `/pkg/...`),
  so people add the store on a device by its plain address, which every page's footer
  shows with the key's fingerprint. Accounts: email, author name (shown on apps' pages),
  password; sessions and API tokens kept by their SHA-256 only; forms carry a per-session
  token; 10 wrong passwords for an email lock it for 15 minutes. Publishing (the website's
  form or `POST /api/publish` with a token): the device's package checks, a manifest
  `"version"` higher than the last, the first account to publish an id owns it, notes as in
  `<id>.md` (kept from the last version when left out), summary ≤ 100 characters,
  description ≤ 8,000 bytes (the device reads a page into 16 KB); the source is rebuilt and
  signed at once. Owners take their apps out (a new version brings one back); the
  operator's `remove` and `disable` take apps and accounts down for good. Every version's
  package is kept; the source lists the newest. Tested by `server/tests/flow.rs`, and by
  hand: three apps published with curl, then added, listed and installed by the
  simulator's Store over the real network (the new script command `realwait MS`). The
  Store app now shows descriptions as Markdown, as the website does (the text view's
  `{x|...}` spans excepted). Not yet: email checks and password resets (they need mail
  sending), the package checks that need the OS's own code (`pkg.c` through the `cc`
  crate, Lua compiling, `app.bin` loading), screenshots on app pages, download counts,
  an address and hosting for the real store, and its key.
- **Step 5, Studio and Desktop (2026-12-10):** Studio's **Project ▸ Publish to Store...**
  (the store's address, an API token checked with `/api/whoami` and remembered only if
  asked, the notes in `<id>.md` beside the project folder; Check Package, the `.pda`,
  then `POST /api/publish`; `../Almanac-Studio/src/storeclient.cpp`, tested against a
  fake store and once against `almanac-server`). Desktop's **File ▸ App Store…** (sources
  added with their fingerprint, signed lists, pages, icons, Install / Update / Replace /
  Remove on a card, through the device's own C code: `store_source_url`,
  `store_fingerprint`, `store_idx.c`, `pkgzip_install`; sources and origins kept in
  Desktop's data folder; `../Almanac-Desktop/src/storeclient.cpp`, tested against this
  repo's signed test source), and Apps on Card installing `.pda` files. Where each app came
  from is kept on the card in `PDA/apps/.origins.json` (approved by the user 2026-12-10),
  written by the device's Store and by Desktop through `os/store.c`, so an app Desktop
  installed is offered as an update on the device (`tests/ui/store.txt`).

## Testing with a local store

Until the real store is online, `../Almanac-Store/tools/devstore.sh` runs one on this PC
(`almanac-server dev`): the SDK's Lua examples published, a test account and token, and a
simulator script that adds the store and opens Store (`pda-sim --script
../Almanac-Store/dev-store/simulator.txt`). It prints what to type in Studio and Desktop.
`--listen 0.0.0.0:8080` lets a device on the same Wi-Fi in. See that repository's README.

## Order of work

1. One-file packages: `os/pkgzip.c` (check, unpack, swap), install of `.pda` files found
   in `PDA/apps/`, and `tools/mkpda.py` / `cargo pda` / Studio writing `.pda` files.
   Simulator only.
2. Signatures and catalogs: `os/ed25519.c` (checked against RFC 8032's test vectors),
   the catalog reader `os/store_idx.c`, and `almanac-store build` making a signed static
   source.
3. The Store app against a fake source in the simulator (`sim/web_fake.c` already serves
   test pages), with `tests/ui/store*.txt`.
4. The server and website (its own repo), run on this PC first and online later. (Done
   on this PC, 2026-12-10.)
5. Studio's Publish, and Desktop's store window. (Done 2026-12-10.)
6. Later: paid apps (licences), plugins.
