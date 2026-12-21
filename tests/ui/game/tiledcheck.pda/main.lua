-- Tiled Check: maps and a tileset saved by Tiled itself (made by tests/ui/game/mktiled.py with Tiled
-- 1.12.2), each checked and listed (tests/ui/gametiled.txt); a tap draws the map, its water and gems
-- moving with Tiled's own animations.
local app = {}
local lines = {}
local shown

local function check(name, ok)
  lines[#lines + 1] = (ok and "ok   " or "FAIL ") .. name
end

-- What every one of the layer formats must give.
local function same(fmt)
  local map = pda.load_map("pkg:level_" .. fmt .. ".tmj")
  if not map then
    check(fmt .. ": loads", false)
    return
  end
  local mi = pda.map_info(map)
  local ground, water = pda.map_layer(map, "ground"), pda.map_layer(map, "water")
  local ok = mi.cols == 30 and mi.rows == 15 and mi.layers == 5 and mi.objects == 10 and
             ground == 2 and water == 3 and pda.map_layer(map, "moss") == 5 and
             pda.tile(map, ground, 0, 14) == 1 and pda.tile(map, ground, 20, 10) == 2 and
             pda.tile(map, water, 12, 13) == 4 and pda.tile(map, ground, 12, 13) == 0 and
             pda.tile(map, ground, 24, 12) == (9 | 0x80000000) and
             pda.tile(map, ground, 26, 12) == (9 | 0x40000000) and
             pda.tile(map, ground, 28, 12) == (9 | 0xA0000000)
  check(fmt .. ": layers, tiles, flips", ok)
  pda.free_map(map)
end

function app.start()
  for _, fmt in ipairs({"csv", "base64", "zlib", "gzip"}) do
    same(fmt)
  end
  check("zstd: refused, not a crash", pda.load_map("pkg:level_zstd.tmj") == nil)
  check("infinite: refused", pda.load_map("pkg:endless.tmj") == nil)

  local map = pda.load_map("pkg:level_zlib.tmj")
  check("map properties", pda.map_prop(map, "title") == "Tiled Check" and pda.map_prop(map, "lives") == 3 and
        pda.map_prop(map, "hard") == false and pda.map_prop(map, "tint") == "#ff336699" and
        pda.map_prop(map, "music") == "theme.mml")
  local g = pda.map_prop(map, "gravity")
  check("a float property, whole: " .. tostring(g), g == 9 or g == 10)
  check("external tileset's tile properties", pda.tile_prop(map, 1, "solid") == true and
        pda.tile_prop(map, 2, "hp") == 3 and pda.tile_prop(map, 3, "platform") == true and
        pda.tile_prop(map, 9, "text") == "This way")
  check("embedded tileset's", pda.tile_prop(map, 18, "loot") == "key" and pda.tile_prop(map, 17, "loot") == nil)
  check("solid and platform", pda.solid(map, 5, 14 * 16 + 2) and not pda.solid(map, 5, 100))
  local spawn = pda.objects(map, "spawn")[1]
  check("a point", spawn and spawn.x == 24 and spawn.y == 192 and spawn.type == "start")
  local gems = pda.objects(map, "gem")
  check("tile objects (bottom left to top left)", #gems == 2 and gems[1].y == 128 and gems[1].tile == 7 and
        gems[2].tile == (7 | 0x80000000))
  local ball = pda.objects(map, "ball")[1]
  check("an object from the embedded tileset", ball and ball.tile == 17)
  local pond = pda.objects(map, "pond")[1]
  check("object properties", pond and pda.object_prop(map, pond.index, "kind") == "swim" and
        pda.object_prop(map, pond.index, "depth") == 2 and pda.object_prop(map, pond.index, "next") == 6)
  check("polygon, ellipse, text kept as objects", #pda.objects(map, "hill") == 1 and
        #pda.objects(map, "cloud") == 1 and #pda.objects(map, "hello") == 1)
  local hidden = pda.objects(map, "hidden")[1]
  check("a hidden object", hidden and hidden.visible == false)
  local box = {x = 40, y = 100, w = 8, h = 15}
  local hit = pda.move(map, box, 0, 300)
  check("falls onto the ground", hit.bottom and box.y == 13 * 16 - 15)

  local sheet = pda.load_sheet("pkg:stones.tsj")
  local si = sheet and pda.sheet_info(sheet)
  check("the tileset as a sheet", si and si.frames == 16)
  local water = sheet and pda.anim(sheet, "spin")
  check("a named animation (gem: name spin)", water ~= nil and pda.anim_ms(sheet, water) == 300 and
        pda.anim_frame(sheet, water, 0) == 6 and pda.anim_frame(sheet, water, 160) == 7)
  local bx, by, bw, bh = pda.frame_box(sheet, 6)
  check("a tile's collision box", bx == 3 and by == 2 and bw == 10 and bh == 12)
  shown = map
end

local page = 1

function app.draw()
  pda.clear(pda.WHITE)
  if page == 1 then
    for i, l in ipairs(lines) do
      pda.text(2, (i - 1) * 10, l, "small")
    end
  else
    pda.draw_map(shown, 120, 40)
    pda.draw_map(shown, 120, 40, "above")
  end
end

-- A tap: the map, drawn ten times a second (its animations moving), and back.
function app.pen_down()
  page = 3 - page
  pda.frames(page == 2 and 10 or 0)
  app.draw()
end

function app.frame()
  app.draw()
end

function app.stop()
  pda.frames(0)
end

return app
