# Compatibility: what apps can count on, and how anything is retired

An app made for Almanac should keep working on every later system, without its maker doing
anything. This page says what is promised, how it is checked, and the only way something
may ever be taken away (user, 2026-12-16).

## What an app counts on

- **`pda.h` version 1** (`PDA_API_VERSION 1`): every function's name, arguments and meaning;
  every constant's value; every structure's layout; and, for C and Rust apps, the **order of
  the function table** (`sdk/native/pda_api.list`), because a built app reaches each function
  by its place.
- **The Lua API:** every `pda.*` function and table, its arguments and results, the callbacks
  (`app.control`, `app.played`, ...) and the names and strings they use (`"no speaker"`).
- **The manifest:** every key's meaning. A system ignores keys it does not know, so a new key
  is never a reason an older system refuses an app (but `"api"` and `"uses"` can be).
- **The package:** a `.pda` folder or zip with `manifest.json`, `main.lua` or `app.bin`
  (`app.riscv32.bin`), `icon.pbm`, the app's own files.
- **The user's data files** (`.ics`, `.vcf`, `.md`, `.json`, ...) and the records and
  documents APIs over them.

## The promise within version 1

Within version 1 things are **only added**: each addition is a revision
(`PDA_API_REVISION`), and an app checks the revision before using something newer. Nothing is
removed, renamed, moved in the table or given another meaning. A fix may change behaviour only
where the old behaviour went against what the documentation says, and a fix that apps might
notice is run against every app we know of first (below) and written in the revision's notes.

What a device has is a different matter from the API: a function stays, but the part behind it
may be missing on a device (no speaker, no camera, another screen size). Apps must handle
`PDA_E_NOENT` and read the screen's size; that is not a compatibility break.

One exception: when something turns out to be **unsafe for the user** (a way to read another
app's data, say), it may be restricted at once, so that it answers `PDA_E_DENIED` or asks the
user. Every function that can be refused already says so, and apps must handle it.

## Deprecating

Something better may replace a function. The old one is then **deprecated**: `pda.h`, the SDK
reference and the guide say "Deprecated since revision N: use ...", Studio's Check Package
warns about it, and the Rust SDK marks it `#[deprecated]`. It keeps working, unchanged, for the
whole of version 1. Deprecating is advice to app makers, never a change for users.

## Retiring: only with version 2

Something can only be taken away by a new major version, `PDA_API_VERSION 2`, and only like this:

1. **Announced at least 12 months ahead**, on the developers' pages, in the Store and in Studio,
   with the list of what goes and what replaces it.
2. A system with version 2 **still runs version 1 apps for at least 2 years** after it ships:
   apps whose manifest says `"api": 1` get the version 1 table and Lua names (a layer over the
   new ones). Only after that may a system drop them, and then it tells the user which of their
   apps no longer run instead of starting them.
3. The Store shows which apps are version 1 only, and Studio offers to move a project over.
4. An app uses version 2 by saying `"api": 2`; a version 1 system does not list it.

There is no version 2 planned. Retiring is the last resort, for a design that blocks the
system's future, never for tidiness.

## How it is checked

- **Every app loads** (`tools/compat.py`): each SDK example is installed in the simulator,
  started, and must stay open with no crash report, on the 8 MB and 16 MB memory sizes (ctests
  `sdk.compat.8`, `sdk.compat.16`, on every push). The Apps repository runs the same check
  over all its apps against the system it pins.
- **The function table only grows:** `sdk/native/pda_api.released` is the table as last
  published; `tools/compat.py` fails if any of its functions moved or went. After a revision is
  published, `tools/compat.py --release` checks and updates it.
- **Layouts and values** are fixed at compile time by `firmware/os/pda_abi.c`.
- **The same pictures from C, Lua and Rust:** the Rust SDK's tests draw each revision's
  examples and must match the system's own screenshots.
