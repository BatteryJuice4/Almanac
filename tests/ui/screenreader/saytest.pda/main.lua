-- Say Test (tests/ui/screenreader.txt): pda.say, pda.say_mode and pda.say_describe (pda.h
-- revision 77). Three boxes it draws itself: in touch to hear a first tap asks describe(x, y)
-- and it answers with the box's name; a pen tap (the second, in touch to hear) presses the box,
-- which it says and writes to result.txt with the screen reader's mode.
local app = {}
local boxes = {{"Apple", 20}, {"Pear", 90}, {"Plum", 160}}
local pressed = {}

local function box_at(x, y)
  for _, b in ipairs(boxes) do
    if x >= b[2] and x < b[2] + 60 and y >= 60 and y < 120 then return b[1] end
  end
end

function app.start()
  pda.title("Say Test")
  pda.say_describe(true)
end

function app.draw()
  for _, b in ipairs(boxes) do
    pda.rect(b[2], 60, 60, 60, pda.TEXT)
    pda.text(b[2] + 8, 84, b[1], "std", pda.TEXT)
  end
end

function app.describe(x, y)
  local name = box_at(x, y)
  pda.say(name and (name .. ", box") or "nothing here")
end

function app.pen_down(x, y)
  local name = box_at(x, y)
  if name then
    pressed[#pressed + 1] = name
    pda.say(name .. " pressed")
    pda.write("result.txt", pda.say_mode() .. ": " .. table.concat(pressed, ", ") .. "\n")
  end
end

return app
