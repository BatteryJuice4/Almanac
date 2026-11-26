# SDK documentation ("Making Apps for Almanac")

The developer guide, an [mdBook](https://rust-lang.github.io/mdBook/) site. The API
reference stays in [`../README.md`](../README.md); the book includes it as its last
chapter.

```sh
tools/docs.sh          # build into build-docs/ (open build-docs/index.html)
tools/docs.sh serve    # http://localhost:3000, rebuilding as you edit
```

Needs `mdbook` (Arch: `pacman -S mdbook`; or `cargo install mdbook`) and Python with
Pillow. mdBook is a build tool only: nothing of it ships on the device.

## Rules

- **Code comes from tested examples.** Quote `sdk/examples/*.pda` with
  `{{#include ../../examples/<app>.pda/main.lua:<anchor>}}` and `-- ANCHOR: <name>` /
  `-- ANCHOR_END: <name>` lines in the Lua, so the book can't drift from code the tests
  run. Short sketches that aren't from an example are fine where they only illustrate a
  call.
- **Screenshots come from the screenshot tests**, never drawn or edited by hand. List
  each in [`images.txt`](images.txt) (name, reference in `tests/ui/ref/`, crop, scale);
  `tools/docimages.py` makes them (into `src/img/`, git-ignored). The ctest
  `docs.images` fails if a chapter uses an image that isn't listed or a listed
  reference is gone. For a new screen, add a `check` to a test script, look at the new
  reference, then list it.
- Show screenshots with `<img class="shot" src="img/NAME.png">` inside
  `<div class="shots"><figure>...</figure></div>` (`theme/almanac.css` keeps the pixel
  art sharp).
- Plain words, short sentences; mark features newer than revision 0 with their
  revision. Check every claim against the code (`sdk/include/pda.h`, `firmware/lua/`).
- Almanac Studio shows this guide in a tab by reading the Markdown itself (SUMMARY.md,
  `{{#include}}`, the `shots` figures, `images.txt`). New mdBook features beyond these
  need a matching change in Studio's `src/guide.cpp`.
