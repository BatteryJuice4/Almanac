# Making games

The user's request (2026-12-20): everything suggested for game makers, in Almanac Studio and on the
device. Their answers: maps in **Tiled's format** (`.tmj` maps, `.tsj` tilesets, JSON), the drawing help
**in `pda.h`** (revision 66) so it is fast and the same in Lua, C and Rust, and the work in the order that
works best. `docs/decisions.md` 2026-12-20.

## The order

1. **The device's game runtime** (`os/game*.c`, `pda.h` revision 66): pictures kept whole, sprite sheets,
   Tiled maps, moving with collisions, the camera, steady frames and held buttons. Everything else stands on it.
2. Its **Lua** binding (`pda.image`, `pda.sheet`, `pda.map` ..., the `frame` callback) and a test game
   with screen tests; then saves and high scores, tunes, particles, paths, scenes (a Lua module).
3. The **Rust SDK** (`pda::game`).
4. **Studio**: the tilemap editor (grid and snapping), the sprite editor (animation, onion skin), the scene
   list, the game tools (boxes, frame rate, slow motion, frame by frame, held keys in recorded tests).
5. **Starters** (platformer, top-down adventure, puzzle; in Lua and Rust) and the guide's chapter
   "Making a game" (`sdk/docs/src/games.md`).

## On the device (revision 66)

- **Pictures** (`pda_image_*`): a PNG read once at full size into the app heap (`os/png.c`'s row reader),
  one byte a pixel: the panel colour matched with an ordered dither, a black-or-white dithered from its
  grey, and a transparent bit (alpha under half). Drawn with flips and Tiled's quarter turn; opaque tiles
  go a row at a time (`ui_fb_pixels_row`).
- **Sprite sheets** (`pda_sheet_*`): a Tiled tileset (`.tsj`: the image cut into frames, Tiled's
  animations named by the tile's `name` property, its collision rectangle from Tiled's collision editor,
  properties) or a PNG with a frame size.
- **Maps** (`pda_map_*`): `.tmj` with tile layers (CSV arrays, base64, zlib or gzip), object layers,
  image layers (parallax, repeat), embedded or `.tsj` tilesets, flip bits, properties. Drawn below the
  sprites (`PDA_MAP_BELOW`) and above them (layers with the property `above`). Tiles with `solid` (or on
  a layer named `collision`) stop `pda_map_move`, which moves a box across then down and says which
  sides it hit; tiles with `platform` stop only from above. Paths on the grid (`pda_map_path`, A*).
- **The camera** (`pda_camera_follow`): the target kept in a dead zone, inside the map.
- **Frames** (`pda_game_frames(fps)`): `PDA_EVT_FRAME` at a steady rate with the time since the last;
  the device stays awake; the app buttons belong to the game while frames run. **Held buttons**
  (`pda_game_pad`): arrows, A and B, Start, from the device's keys (a PDA's buttons, a phone's keys and
  number keys, a keyboard) and the pen (`pda_game_pen`).
- **Borrowed buttons** (`pda_keys_borrow`, revision 73): without frames too, an app can take the front
  buttons (a PDA's four, a phone's shortcut keys) and a phone's soft and number keys as separate keys
  of its own (`PDA_KEY_APP1` ..., press and release, `pda_keys_held`), as Palm games took the quick
  buttons for moving and firing. They go back when the app closes; Home and Power are never lent.
- **Tunes** (`pda_tune_*`): music written as text (a small MML: tempo, octave, notes and lengths),
  on the speaker when there is one (three square-wave voices through `os/aout.c`), else the buzzer
  (one voice: effects interrupt the music). Quiet when Sounds are Off.
- **Saves and scores**: `pda_game_save/load` (slots in the app's folder, written whole), high-score
  tables `pda_scores_add/get` (plain text).
- **Particles** (`pda_particles_*`): a pool of dots and squares with speed, spread, gravity and life.

Scenes are a Lua module (`sdk/lua/scene.lua`: `scene.go`, files `scenes/<name>.lua`) and, in Rust, an `enum` in the app, not `pda.h`.

**Files from Tiled itself** (2026-12-21): `tests/ui/game/mktiled.py` writes Tiled's own sources (`.tmx`, `.tsx`:
every layer format, an infinite map, animated tiles, a Wang set, classes, every kind of property, an embedded
tileset, a group layer, an image layer, flipped tile objects, points, ellipses, polygons, text) and has Tiled
(1.12.2, `TILED=`) export them as `.tmj` / `.tsj` into `tiledcheck.pda/`; `tests/ui/gametiled.txt` checks them on
the device (zstd and infinite maps are refused cleanly; a float property is read whole, rounded) and Studio's
`test_game` reads and writes them back.

## In Studio

- **Tilemap editor**: a tileset from a PNG with a tile size of any width and height; stamp, fill, rectangle,
  eraser, picker; a grid whose cell size and offset change, snapping on (a key turns it off), zoom; maps
  bigger than the screen with a box showing the device's screen (PDA or phone); layers (below, main,
  above), tile properties (solid, platform, ladder, damage, any), an objects layer for sprites and markers
  placed on the grid or freely, with names and properties. Saved as Tiled's `.tmj` / `.tsj`.
- **Sprite editor**: frames of a sheet drawn in the pixel editor, named animations with frame times, a
  preview that plays, onion skin, the collision box. Saved as a `.tsj` tileset.
- **Tune editor** (2026-12-21): `.mml` files with three voices (`@0`-`@2`), read exactly as `os/game_tune.c`
  reads them, a piano roll, playing as the speaker does, WAV export, and the code for the app written on saving
  (`sounds/<name>.lua`, `.h` or `.rs`). **Sound-effect maker**: presets (Coin, Jump, Hit, Laser, Power-up,
  Explosion, Blip, Fall) and a few numbers to a short tune for voice 1 or 2.
- **Scenes**: the project's maps and `scenes/` in a list, new ones from a template, Run from one.
- **Game tools** (Device): collision boxes drawn over the game, the frame rate, slow motion, frame by
  frame, the device's real speed; held keys kept in recorded tests.

## Status

Planned 2026-12-20; built in the order above.

- **Step 1 done in the simulator 2026-12-20** (revision 66): `os/game.c` (frames, buttons, camera, saves, scores,
  particles, the tools' hooks), `os/game_img.c` (pictures, sheets, properties), `os/game_map.c` (maps, collisions,
  paths), `os/game_tune.c` (tunes), `os/png.c`'s `png_decode_rows`; Lua in `lua/lua_game.c` (`pda.load_image`,
  `pda.load_sheet`, `pda.load_map` ...; `pda.image` was already the picture control). Tests: `tests/ui/game.txt`
  (Hopper, a small platformer drawn by `tests/ui/game/mkhopper.py`, and Game Check, every call), `tests/ui/flipgame.txt`
  (the phone's keys). Untested on hardware: the speed of drawing a full map each frame on the RP2350 is not known.
- **Scenes done 2026-12-20**: `sdk/lua/scene.lua` (`scene.app`, `go`, `back`, `data`), `tests/ui/game/scenes.pda`,
  `tests/ui/scenes.txt`. **Studio 2026-12-20**: the map editor (`1ee3690`), the sprite editor (`52aeac7`), Device ▸
  Game (`a603c27`).
- **Starters 2026-12-20** (Studio `08f27e3`: a platform game, a top-down adventure, a box-pushing puzzle, in Lua and
  Rust) and **the guide's chapter** "Making a game" (`sdk/docs/src/games.md`, quoting Hopper and the scenes test app).
  Rust games keep their scenes as an `enum` in the app (the starters show how) rather than a trait in the SDK: the
  enum needs nothing new in `pda::game`.
- **The rest of Studio's part 2026-12-20**: held keys in recorded tests (`37b5d1d`), Project ▸ New Scene... and Run ▸
  Run from Scene (`2ad2165`; `scene_start.lua` in the installed copy, read by `scene.lua`, `tests/ui/scenestart.txt`),
  and the frame rate in the Performance dock (`b93ad42`; `simlib_work_t.fps_asked`/`fps`). **The plan is done.**
