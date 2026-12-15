-- Water: glasses of water drunk today, and two icons in the launcher's title row (pda.h
-- revision 42): a glass with today's count, and a tick that is dark once the day's eight are
-- drunk. The user is asked once whether the app may show them; a tap on one opens the app.

local ID_PLUS, ID_MINUS = 1, 2
local GOAL = 8

-- ANCHOR: icons
-- 16 x 16 pictures as 64 hex digits: two bytes a row, the top bit leftmost.
local GLASS = "00007ffe4002400220042ff42ff42ff417e817e817e817e808100ff000000000"
local TICK = "0000000000020006000c00180030606030c019800f0006000000000000000000"
-- ANCHOR_END: icons

local count, day, opened_from = 0, "", nil

local app = {}

local function today()
  local d = pda.date(pda.now())
  return string.format("%04d-%02d-%02d", d.year, d.month, d.day)
end

-- "2026-12-14 3": the day and its count; another day starts again at 0.
local function load()
  local saved = pda.read("water.txt") or ""
  local d, n = saved:match("^(%S+) (%d+)")
  day = today()
  count = d == day and tonumber(n) or 0
end

local function save()
  pda.write("water.txt", day .. " " .. count)
end

-- ANCHOR: show
-- Both icons, each time the count changes. false: the user said no (asked only once).
local function show_icons()
  local allowed = pda.title_icon(0, {bits = GLASS, label = "Glasses today", text = tostring(count)})
  if allowed then
    pda.title_icon(1, {bits = TICK, label = "Day's goal", on = count >= GOAL})
  end
end
-- ANCHOR_END: show

function app.start()
  load()
  -- ANCHOR: tapped
  local id = pda.title_icon_tapped() -- which icon opened the app, or nil
  if id then
    opened_from = id == 0 and "its glass" or "its tick"
  end
  -- ANCHOR_END: tapped
  pda.title("Water")
  pda.button{id = ID_MINUS, x = 20, y = 170, w = 90, h = 40, text = "-", font = "large"}
  pda.button{id = ID_PLUS, x = 130, y = 170, w = 90, h = 40, text = "+", font = "large"}
  show_icons()
end

function app.draw()
  pda.fill_rect(0, 20, pda.SCREEN_W, 140, pda.BG)
  local s = count .. " / " .. GOAL
  pda.text((pda.SCREEN_W - pda.text_width(s, "large")) // 2, 70, s, "large")
  local label = count >= GOAL and "Enough for today" or "glasses today"
  pda.text((pda.SCREEN_W - pda.text_width(label, "bold")) // 2, 110, label, "bold")
  if opened_from then
    local t = "Opened from " .. opened_from .. " in the title row"
    pda.text((pda.SCREEN_W - pda.text_width(t, "small")) // 2, 140, t, "small")
  end
end

function app.control(id)
  if id == ID_PLUS then
    count = count + 1
  elseif id == ID_MINUS and count > 0 then
    count = count - 1
  end
  save()
  show_icons()
  app.draw()
end

return app
