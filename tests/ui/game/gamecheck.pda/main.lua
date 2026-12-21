-- Game Check: pda.h revision 66's calls, each checked and listed (tests/ui/game.txt), on a copy of
-- Hopper's map and pictures.
local app = {}
local lines = {}

local function check(name, ok)
  lines[#lines + 1] = (ok and "ok   " or "FAIL ") .. name
end

function app.start()
  local map = pda.load_map("pkg:meadow.tmj")
  check("map loads", map ~= nil)
  if not map then
    return
  end
  local mi = pda.map_info(map)
  check("size 40 x 15 of 16", mi.cols == 40 and mi.rows == 15 and mi.tile_w == 16 and mi.w == 640)
  check("layers, objects", mi.layers == 3 and mi.objects == 8)
  check("layer by name", pda.map_layer(map, "treetops") == 3 and pda.map_layer(map, "nope") == nil)
  check("map property", pda.map_prop(map, "title") == "Meadow")
  check("tile property", pda.tile(map, 1, 0, 13) == 1 and pda.tile_prop(map, 1, "solid") == true)
  check("zlib layer read", pda.tile(map, "treetops", 5, 10) == 9)
  check("solid and open", pda.solid(map, 5, 13 * 16 + 2) and not pda.solid(map, 5, 100))
  local goal = pda.objects(map, "goal")[1]
  check("object and its property", goal and goal.y == 12 * 16 and pda.object_prop(map, goal.index, "next") == "level2")
  check("coins by class", #pda.objects(map, "coin") == 6)
  local box = {x = 20, y = 100, w = 8, h = 15}
  local hit = pda.move(map, box, 0, 200)
  check("falls onto the ground", hit.bottom and box.y == 13 * 16 - 15)
  hit = pda.move(map, box, 0, 0)
  check("standing", hit.bottom)
  box.x, box.y = 24 * 16 - 20, 12 * 16 - 15
  hit = pda.move(map, box, 40, 0)
  check("stopped by the wall", hit.right and box.x == 24 * 16 - 8)
  local p = pda.path(map, 1, 12, 30, 12)
  check("a path round the wall", p and #p > 29 and p[#p][1] == 30)
  check("no path into rock", pda.path(map, 1, 12, 1, 14) == nil)
  local cx, cy = pda.camera(map, 600, 100, 0, 0, 240, 240)
  check("camera kept in the map", cx == 400 and cy == 0)
  local hero = pda.load_sheet("pkg:hero.tsj")
  check("sheet loads", hero ~= nil)
  local si = pda.sheet_info(hero)
  check("4 frames, 1 animation", si.frames == 4 and si.anims == 1)
  local walk = pda.anim(hero, "walk")
  check("animation frames", pda.anim_frame(hero, walk, 0) == 1 and pda.anim_frame(hero, walk, 130) == 2 and
        pda.anim_frame(hero, walk, 250) == 1 and pda.anim_ms(hero, walk) == 240)
  local bx, by, bw, bh = pda.frame_box(hero, 0)
  check("collision box", bx == 4 and by == 1 and bw == 8 and bh == 15)
  check("frame property", pda.frame_prop(hero, 1, "name") == "walk")
  local plain = pda.load_sheet("pkg:tiles.png", 16, 16)
  check("a PNG as a sheet", pda.sheet_info(plain).frames == 16)
  check("a tune", pda.tune(1, "T120 O4 L8 C D E F# G4. R B-16 >C") == true)
  check("a wrong tune", not pcall(pda.tune, 1, "H"))
  check("saved game", pda.save_game(3, "level 2") and pda.load_game(3) == "level 2" and pda.saved(3) ~= nil)
  pda.save_game(3, nil)
  check("deleted save", pda.load_game(3) == nil)
  pda.add_score("best", "Ann", 50)
  pda.add_score("best", "Bo", 70)
  local place = pda.add_score("best", "Cy", 60)
  local s = pda.scores("best")
  check("high scores", place == 2 and #s == 3 and s[1].name == "Bo" and s[3].score == 50)
  pda.particles(10, 10, 20, {speed = 50})
  local alive = pda.step_particles(100)
  pda.step_particles(250)
  check("particles", alive == 20 and pda.step_particles(250) == 0)
end

function app.draw()
  pda.clear(pda.WHITE)
  for i, l in ipairs(lines) do
    local col, row = (i - 1) // 22, (i - 1) % 22
    pda.text(2 + col * 120, row * 10, l, "small")
  end
end

return app
