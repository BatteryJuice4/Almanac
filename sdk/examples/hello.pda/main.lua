-- Hello: a small tour of the pda module. Tap the button to count, draw in the box,
-- pick a shape from the list. The count is saved across runs.

local ui = require("ui")   -- hello.pda/ui.lua

local ID_COUNT, ID_SAVE, ID_SHAPE, ID_CLEAR = 1, 2, 3, 4
local MENU_ABOUT, MENU_RESET = 10, 11

local PAD = {x = 120, y = 60, w = 112, h = 112}   -- the drawing box
local shapes = {"Dot", "Square", "Ring"}
local count = 0
local last                                         -- previous pen point in the box

local app = {}

function app.start()
  count = tonumber(pda.read("count.txt") or "") or 0
  pda.title("Hello")
  pda.button{id = ID_COUNT, x = 8, y = 26, w = 100, text = "Count: " .. count}
  pda.checkbox{id = ID_SAVE, x = 8, y = 48, text = "Save count", on = true}
  pda.label{id = 20, x = 8, y = 72, text = "Pen shape:", font = "bold"}
  pda.list{id = ID_SHAPE, x = 8, y = 88, w = 100, h = 50, items = shapes, sel = 1}
  pda.button{id = ID_CLEAR, x = 120, y = 178, w = 112, text = "Clear"}
  pda.menu{
    {"Options", {MENU_RESET, "Reset Count", "R"}, {MENU_ABOUT, "About Hello"}},
  }
end

function app.draw()
  pda.rect(PAD.x, PAD.y, PAD.w, PAD.h)
  pda.text(PAD.x, 26, "Draw here:")
  ui.footer("API " .. pda.API_VERSION .. (pda.color_mode() and ", color" or ", mono"))
end

local function inside(x, y)
  return x > PAD.x and y > PAD.y and x < PAD.x + PAD.w - 1 and y < PAD.y + PAD.h - 1
end

local function ink(x, y)
  local shape = shapes[pda.get(ID_SHAPE) or 1]
  if shape == "Dot" and last then
    pda.line(last.x, last.y, x, y, pda.INK)
  elseif shape == "Square" then
    pda.fill_rect(x - 2, y - 2, 5, 5, pda.INK)
  elseif shape == "Ring" then
    pda.circle(x, y, 4, pda.INK)
    pda.circle(x, y, 2, pda.BG)
  end
  last = {x = x, y = y}
end

function app.pen_down(x, y)
  last = nil
  if inside(x, y) then ink(x, y) end
end

function app.pen_move(x, y)
  if inside(x, y) then ink(x, y) else last = nil end
end

function app.control(id, value)
  if id == ID_COUNT then
    count = count + 1
    pda.set(ID_COUNT, "Count: " .. count)
  elseif id == ID_CLEAR then
    pda.fill_rect(PAD.x + 1, PAD.y + 1, PAD.w - 2, PAD.h - 2, pda.BG)
  end
end

function app.menu(id)
  if id == MENU_ABOUT then
    pda.alert("About Hello", "A sample app for the PDA SDK, written in Lua.")
  elseif id == MENU_RESET then
    if pda.alert("Reset Count", "Set the count back to 0?", "Reset|Cancel", "confirm") == 1 then
      count = 0
      pda.set(ID_COUNT, "Count: 0")
    end
  end
end

function app.stop()
  if pda.get(ID_SAVE) then
    pda.write("count.txt", tostring(count))
  end
end

return app
