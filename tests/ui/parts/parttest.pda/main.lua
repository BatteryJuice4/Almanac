-- For tests/ui/parts.txt: what pda.feature() says, and what the feature callback heard.
local app = {}
local heard = "nothing yet"

local function show()
  pda.title("Part Test")
  pda.fill_rect(0, 20, pda.SCREEN_W, 200, pda.BG)
  for i, name in ipairs {"location", "camera", "nfc", "wifi", "telepathy"} do
    pda.text(8, 14 + i * 18, name .. ": " .. tostring(pda.feature(name)))
  end
  local loc = pda.location()
  pda.text(8, 130, "position: " .. (loc and "yes" or tostring(loc)))
  pda.text(8, 150, "heard: " .. heard)
end

function app.start() end
function app.draw() show() end
function app.feature(name, where)
  heard = name .. " " .. tostring(where)
  show()
end
function app.pen_down() show() end

return app
