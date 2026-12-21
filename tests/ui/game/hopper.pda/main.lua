-- Hopper: the test game for pda.h revision 66 (tests/ui/game.txt). A map made as Tiled makes them
-- (meadow.tmj), a hero from a tileset with an animation and a collision box (hero.tsj), coins to
-- pick up, a tune, sparks, a high score and a saved game.
local app = {}
local map, hero, walk, info
local p = {x = 0, y = 0, w = 8, h = 15, vx = 0, vy = 0, fx = 0, fy = 0, ground = false, face = ""}
local cam_x, cam_y = 0, 0
local coins, clock = 0, 0
local box_dx, box_dy -- the hero's box inside its frame

local function overlaps(a, o)
  return a.x < o.x + o.w and o.x < a.x + a.w and a.y < o.y + o.h and o.y < a.y + a.h
end

-- ANCHOR: draw
local function draw()
  pda.clear(pda.WHITE)
  pda.draw_map(map, cam_x, cam_y)
  local frame = 0
  if not p.ground then
    frame = 3
  elseif p.vx ~= 0 then
    frame = pda.anim_frame(hero, walk, clock)
  end
  pda.draw_frame(hero, frame, p.x - box_dx - cam_x, p.y - box_dy - cam_y, p.face)
  pda.draw_map(map, cam_x, cam_y, "above")
  pda.draw_particles(cam_x, cam_y)
  pda.fill_rect(0, 0, 70, 12, pda.WHITE)
  pda.text(2, 1, "Coins: " .. coins, "small", pda.BLACK)
end
-- ANCHOR_END: draw

-- ANCHOR: start
function app.start()
  map = assert(pda.load_map("pkg:meadow.tmj"))
  hero = assert(pda.load_sheet("pkg:hero.tsj"))
  walk = pda.anim(hero, "walk")
  info = pda.map_info(map)
  box_dx, box_dy = pda.frame_box(hero, 0)
  local start = pda.objects(map, "player")[1]
  p.x, p.y = start.x, start.y - p.h
  pda.menu{{"Game", {1, "Save", "S"}}}
  pda.frames(30)
  draw()
end
-- ANCHOR_END: start

app.draw = draw

-- ANCHOR: frame
function app.frame(dt, n)
  clock = clock + dt
  local pad = pda.pad()
  p.vx = (pad.right and 1 or 0) - (pad.left and 1 or 0)
  if p.vx ~= 0 then
    p.face = p.vx < 0 and "x" or ""
  end
  if pad.a and p.ground then
    p.vy = -380 -- pixels a second
    pda.tune(1, "T200 O5 C16 G16")
  end
  p.vy = math.min(p.vy + 900 * dt // 1000, 300)
  -- sub-pixel steps kept in 1/1000 pixel
  p.fx = p.fx + p.vx * 80 * dt
  p.fy = p.fy + p.vy * dt
  local dx, dy = p.fx // 1000, p.fy // 1000
  p.fx, p.fy = p.fx - dx * 1000, p.fy - dy * 1000
  local hit = pda.move(map, p, dx, dy)
  if hit.bottom or hit.top then
    p.vy = 0
  end
  p.ground = hit.bottom
  for _, o in ipairs(pda.objects(map, "coin")) do
    if o.visible and overlaps(p, o) then
      pda.set_object(map, o.index, o.x, o.y, false)
      coins = coins + 1
      pda.particles(o.x + 8, o.y + 8, 12, {speed = 60, life = 400, gravity = 120, size = 2, color = pda.BLACK})
      pda.tune(2, "T240 O6 E32 A32")
    end
  end
  pda.step_particles(dt)
  cam_x, cam_y = pda.camera(map, p.x + p.w // 2, p.y + p.h // 2, cam_x, cam_y)
  draw()
end
-- ANCHOR_END: frame

-- ANCHOR: save
function app.menu(id)
  if id == 1 then -- Save: where the hero is, and the coins
    pda.save_game(0, string.format("%d %d %d", p.x, p.y, coins))
    pda.add_score("coins", "Tester", coins)
  end
end
-- ANCHOR_END: save

function app.stop()
  pda.frames(0)
end

return app
