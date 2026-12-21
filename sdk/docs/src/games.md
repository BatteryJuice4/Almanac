# Making a game

Revision 66 gives games their own calls. Pictures are kept whole and drawn many times. Sprite
sheets are cut into frames with animations. Maps come from Tiled with collisions, a camera and
paths. Frames arrive at a steady rate, and the buttons are read while they are held. There are
also tunes, saved games, high scores and sparks. They are in `pda.h`, so a game in Lua, C or Rust
calls the same code, and it runs as fast in all three.

This chapter builds on [Drawing](drawing.md). The calls are listed in the reference under
"Games". The examples are the OS's test game Hopper (`tests/ui/game/hopper.pda`) and a small
game made of scenes (`tests/ui/game/scenes.pda`).

<div class="shots">
<figure><img class="shot" src="img/game-start.png"><figcaption>Hopper: a Tiled map, a hero from a sprite sheet</figcaption></figure>
<figure><img class="shot" src="img/game-walk.png"><figcaption>Walking right, the camera following</figcaption></figure>
</div>

## Start from a starter

In Almanac Studio, **File ▸ New Project** offers three games to start from, in Lua or Rust:

- **A platform game**: run and jump through a level, pick up gems, find the door. A best time
  is kept.
- **A top-down adventure**: find a key, open a door, reach a chest, keep away from slimes that
  follow you. The game is saved when you leave.
- **A box-pushing puzzle**: three rooms, undo, the fewest moves kept.

Each one comes with its pictures, its maps and its scenes. Change the art and the maps first,
then the rules.

## Pictures: the sprite editor

Open a `.tsj` file in Studio, or use **Project ▸ New Sprite Sheet...**. A sheet is one PNG
cut into frames of the same size. In the sprite editor you can:

- draw each frame pixel by pixel in the panel's eight colours, or clear;
- see the frame before it faintly underneath (**Onion skin**), to draw movement;
- drag the frame's **collision box** with the Box tool. `pda.frame_box` reads it back, and
  your game moves that box rather than the whole frame;
- name **animations**, give each frame a time, and watch the preview play.

Colours are matched to the panel. A black-and-white screen shows them as black or white, so
draw with black outlines and few greys.

The files are Tiled's own (`.tsj` beside its `.png`), so you can also make them in
[Tiled](https://www.mapeditor.org/).

## Levels: the map editor

Open a `.tmj` file, or use **Project ▸ New Map...**. Add a tileset on the left, choose a tile
(drag across several for a block), and paint:

- **Stamp**, **Fill**, **Rectangle**, **Eraser**, and **Pick** (or the right button) to
  take a tile from the map.
- The **grid** can be any size and start anywhere. With **Snap** on, objects land on it.
  Hold Alt to place one freely.
- **Objects** mark places: the player's start, coins, doors, enemies. They can be points,
  rectangles or tiles. Give them a name or a class and your game finds them with
  `pda.objects`.
- **Layers**: tick **Over the sprites** for a layer drawn after your characters, such as
  treetops.
- **Chosen tile**: **Solid** tiles stop `pda.move`. **Platform** tiles stop only what falls
  onto them. A class and other properties are read with `pda.tile_prop`.
- The dashed lines show one screen of the device (PDA, phone or a large screen), so you can
  see what fits.

## Loading

Names starting `pkg:` are files in your app's package:

```lua
{{#include ../../../tests/ui/game/hopper.pda/main.lua:start}}
```

`pda.frames(30)` asks for 30 frames a second. While frames run, the device stays on. The app
buttons, a phone's number keys and Back belong to the game.

## The frame

Each frame calls `frame(dt, n)`: `dt` is the time since the last frame in milliseconds. Move
things by `dt`, not by a fixed step, so the game runs at the same speed when a frame is late:

```lua
{{#include ../../../tests/ui/game/hopper.pda/main.lua:frame}}
```

A few things to notice:

- **`pda.pad()`** says which buttons are held now: the arrows, A, B and Start. On a PDA the
  arrows are also the first two app buttons and A is the fourth; on a phone they are 2, 4, 6,
  8 and 5. `pda.pen()` says where the pen is while it is down.
- **Positions are whole pixels.** Speeds in pixels a second are kept in thousandths of a pixel
  (`p.fx`, `p.fy`) and only whole pixels are moved.
- **`pda.move(map, box, dx, dy)`** moves the box across, then down, stopping at solid tiles. It
  says which sides hit something. `bottom` is also true when the box is standing on the ground.
- **`pda.camera`** keeps the hero in the middle third of the screen, inside the map.

## Drawing

Draw the map below, then your sprites, then what goes over them, then the score:

```lua
{{#include ../../../tests/ui/game/hopper.pda/main.lua:draw}}
```

`pda.draw_map` draws the part of the map the camera sees, and animated tiles move by
themselves. `pda.draw_frame` draws a sheet's frame. `"x"` mirrors it, so one walking animation
serves both ways.

Drawing a whole screen takes time on the device. The starters draw only when something on the
screen changed, and a still screen uses the least battery.

## Sound, saves and scores

```lua
{{#include ../../../tests/ui/game/hopper.pda/main.lua:save}}
```

- **Tunes** are written as text: `pda.tune(1, "T200 O5 C16 G16")` (tempo, octave, notes with
  their lengths). Voice 0 is for music and voices 1 and 2 for effects. On a buzzer they take
  turns; with a speaker they play together. They are silent when the user turned sounds off.
- **The tune editor**: **Project ▸ New Tune...** makes `sounds/<name>.mml`, a file with up to three
  voices (`@0`, `@1`, `@2`; lines starting with `;` are notes for you). Studio draws the notes as a
  piano roll, plays them as the device's speaker does, and can export a WAV. Saving also writes the
  code your app uses: `require("sounds.theme").play()` in Lua, `#include "../sounds/theme.h"` in C,
  `include!("../sounds/theme.rs")` in Rust. **Project ▸ New Sound Effect...** (or **Sound Effect...**
  in the editor) turns a few numbers into a short effect: start from Coin, Jump, Hit, Laser, Power-up,
  Explosion, Blip or Fall, change the pitches, steps, loudness and roughness, or press **Surprise Me**.
- **Saved games**: `pda.save_game(slot, text)` keeps up to 16 KB of text in slots 0 to 9.
  `pda.load_game(slot)` gives it back.
- **High scores**: `pda.add_score(table, name, score)` keeps the ten best and returns the new
  score's place. Pass `true` at the end when lower is better, such as a time.

## Scenes

A game is usually several screens: a title, the levels, the end. `scene.lua` (in the SDK's
`sdk/lua/`, and in every Lua game starter) keeps each one in its own file,
`scenes/<name>.lua`. Each file returns the callbacks it needs, plus `enter` and `leave`.
`main.lua` is one line:

```lua
return require("scene").app{first = "title"}
```

`scene.go("over", 3)` changes scene. The frames stop, the controls are taken away, the next
scene's `enter` gets what was passed, and it is drawn. `scene.back()` goes to the scene before.
`scene.data` is a table every scene shares. A scene is loaded once, so its own variables last
between visits:

```lua
{{#include ../../../tests/ui/game/scenes.pda/scenes/over.lua:all}}
```

<div class="shots">
<figure><img class="shot" src="img/scenes-title.png"><figcaption>A title scene with a button</figcaption></figure>
<figure><img class="shot" src="img/scenes-over.png"><figcaption>The end, with what the scenes share</figcaption></figure>
</div>

The OS draws the controls first and then calls `draw`. A scene with buttons clears only
around them.

In Studio, **Project ▸ New Scene...** makes a scene file from a template, and **Run ▸ Run from
Scene** starts the game at any scene, so you can try the third level without playing the first
two.

In Rust the starters keep their scenes as an `enum`, and `pda::game` has the same calls as Lua.

## Testing a game

In Studio, **Device ▸ Game** has tools for the simulated device:

- **Speed**: half, a quarter or an eighth, to watch a jump closely. The game still sees its
  usual frame time.
- **Pause**, **Go On** and **One Frame**, to step through a collision.
- **Collision Boxes**: the boxes given to `pda.move`, drawn over the screen.

The **Performance** dock shows how many frames came in the last second, of the number asked
for. Fewer means each frame takes too long: draw less, or ask for fewer frames. When you record
a test, a button held down is kept as held, for as long as you held it.

<div class="shots">
<figure><img class="shot" src="img/game-boxes.png"><figcaption>Collision boxes shown</figcaption></figure>
</div>

In a test script (see [Testing your app](testing.md)), `key right down` and `key right up`
hold a button, and `game slow`, `game pause`, `game step`, `game boxes on` and
`game fps 30` are the same tools. `game fps 30` fails the test when the game runs much slower.
Try your game at the device's speed (**Device ▸ Speed ▸ Like Almanac Rev 1**), because the
device is much slower than a PC.

## Other screens

Read the screen's size from `pda.SCREEN_W` and `pda.SCREEN_H`, never 240. A phone's screen is
shorter, and a larger device shows more of the map. The camera keeps working either way.
