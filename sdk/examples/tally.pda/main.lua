-- Tally: counts things (people through a door, laps, birds) with big + and - buttons.
-- The SDK tutorial app: sdk/docs/src/tutorial.md builds it step by step, quoting the
-- parts between the ANCHOR lines, so keep those when editing.

-- ANCHOR: ids
local ID_PLUS, ID_MINUS, ID_WHAT = 1, 2, 3
local MENU_RESET, MENU_ABOUT = 10, 11
local THINGS = {"People", "Laps", "Birds", "Cups of tea"}
-- ANCHOR_END: ids

-- ANCHOR: state
local count = 0
-- ANCHOR_END: state

local app = {}

-- ANCHOR: load
-- Reads the saved count and choice ("12 3": count, then the item in THINGS).
local function load()
  local saved = pda.read("tally.txt")
  if saved then
    local n, what = saved:match("^(%-?%d+) (%d+)")
    count = tonumber(n) or 0
    return tonumber(what) or 1
  end
  return 1
end
-- ANCHOR_END: load

-- ANCHOR: start
function app.start()
  local what = load()
  pda.title("Tally")
  pda.popup{id = ID_WHAT, x = 150, y = 0, w = 88, items = THINGS, sel = what}
  pda.button{id = ID_MINUS, x = 20, y = 170, w = 90, h = 40, text = "-", font = "large"}
  pda.button{id = ID_PLUS, x = 130, y = 170, w = 90, h = 40, text = "+", font = "large"}
  -- ANCHOR_END: start
  -- ANCHOR: menu
  pda.menu{
    {"Options", {MENU_RESET, "Reset", "R"}, {MENU_ABOUT, "About Tally"}},
  }
  -- ANCHOR_END: menu
  -- ANCHOR: start_end
end
-- ANCHOR_END: start_end

-- ANCHOR: draw
-- The count, big and centred, with what is counted under it.
function app.draw()
  pda.fill_rect(0, 40, pda.SCREEN_W, 110, pda.BG)
  local s = tostring(count)
  pda.text((pda.SCREEN_W - pda.text_width(s, "large")) // 2, 80, s, "large")
  local label = THINGS[pda.get(ID_WHAT)]
  pda.text((pda.SCREEN_W - pda.text_width(label, "bold")) // 2, 120, label, "bold")
end
-- ANCHOR_END: draw

-- ANCHOR: control
function app.control(id, value)
  if id == ID_PLUS then
    count = count + 1
  elseif id == ID_MINUS and count > 0 then
    count = count - 1
  end
  app.draw()
end
-- ANCHOR_END: control

-- ANCHOR: keys
-- The hardware up and down buttons count too.
function app.key(name)
  if name == "up" then
    app.control(ID_PLUS)
  elseif name == "down" then
    app.control(ID_MINUS)
  end
end
-- ANCHOR_END: keys

-- ANCHOR: menu_fn
function app.menu(id)
  if id == MENU_RESET then
    if pda.alert("Reset", "Set the count back to 0?", "Reset|Cancel", "confirm") == 1 then
      count = 0
      app.draw()
    end
  elseif id == MENU_ABOUT then
    pda.alert("About Tally", "Counts things. An example app for the Almanac SDK.")
  end
end
-- ANCHOR_END: menu_fn

-- ANCHOR: stop
function app.stop()
  pda.write("tally.txt", count .. " " .. pda.get(ID_WHAT))
end
-- ANCHOR_END: stop

return app
