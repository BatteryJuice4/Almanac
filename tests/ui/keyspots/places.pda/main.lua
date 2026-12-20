-- Places (tests/ui/flipspots.txt): what pda.key_spots does. Single places (cards), a grid with
-- more to scroll to on the right, a map that keeps every arrow, and controls around them.
local app, at, said, first, mx, my, pen = {}, "", "", 0, 0, 0, ""
local screen = pda.screen()
local W, H = screen.width, screen.height
local cards = {{6, 40, 36, 44}, {50, 40, 36, 44}, {94, 48, 36, 44}}

local function say()
  pda.fill_rect(0, 182, W, 46, pda.BG)
  pda.text(4, 184, "At " .. at .. "  " .. pen, "std", pda.TEXT)
  pda.text(4, 200, said, "std", pda.TEXT)
end

local function places(with_map)
  local t = {cards[1], cards[2], cards[3],
             {6, 100, 120, 60, cols = 6, rows = 3, edges = first < 4 and "r" or ""}}
  if with_map then t[5] = {140, 40, 94, 120, edges = "udlr"} end
  return pda.key_spots(t)
end

function app.start()
  pda.title("Places")
  pda.button{id = 1, x = 4, y = 18, w = 50, text = "Top"}
  pda.button{id = 2, x = 4, y = H - 18, w = 50, text = "Clear"}
  pda.button{id = 3, x = 60, y = H - 18, w = 60, text = "Go to 9"}
  pda.menu{{"Places", {10, "Say"}}}
end

function app.draw()
  for i, c in ipairs(cards) do
    pda.fill_rect(c[1], c[2], c[3], c[4], i == 2 and pda.TEXT or pda.BG)
    pda.rect(c[1], c[2], c[3], c[4], pda.TEXT)
  end
  for i = 0, 17 do
    local x, y = 6 + i % 6 * 20, 100 + i // 6 * 20
    local dark = (i + i // 6 + first) % 2 == 0
    pda.fill_rect(x, y, 20, 20, dark and pda.TEXT or pda.BG)
    pda.text(x + 4, y + 4, tostring(i % 6 + first), "small", dark and pda.BG or pda.TEXT)
  end
  pda.fill_rect(140, 40, 94, 120, pda.BG)
  pda.rect(140, 40, 94, 120, pda.TEXT)
  pda.text(150 + mx * 8, 60 + my * 8, "+", "large", pda.TEXT)
  said = places(true) and "keys" or "pen"
  say()
end

function app.spot(i, cell) at = i and (i .. "," .. cell) or "a control"; say() end
function app.pen_down(x, y) pen = "down " .. x .. "," .. y; say() end
function app.pen_up(x, y) pen = "up " .. x .. "," .. y; say() end

function app.key(name)
  local i = pda.key_spot()
  if i == 5 then
    mx = mx + (name == "left" and -1 or name == "right" and 1 or 0)
    my = my + (name == "up" and -1 or name == "down" and 1 or 0)
  elseif i == 4 and name == "right" then
    first = first + 1
  end
  app.draw()
  said = "key " .. name; say()
end

function app.control(id)
  if id == 2 then pda.key_spots{}; said = "none" end
  if id == 3 then places(true); said = tostring(pda.key_spot(4, 9)) .. tostring(pda.key_spot(9)) end
  say()
end
function app.menu() pda.alert("Places", "The frame waits under this.") end
return app
