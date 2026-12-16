-- Room: how much memory the app has, uses and has left (pda.h revision 46): pda.memory.
local app = {}

local BAR, USED, PEAK, LARGEST, TAKE, FREE = 1, 2, 3, 4, 5, 6
local kept = {} -- what Take holds on to

local function kb(n)
  return string.format("%d KB", n // 1024)
end

-- ANCHOR: memory
local function show()
  local m = pda.memory()
  pda.set(BAR, m.used * 100 // m.total)
  pda.set(USED, "In use: " .. kb(m.used) .. " of " .. kb(m.total))
  pda.set(PEAK, "Most so far: " .. kb(m.peak))
  pda.set(LARGEST, "Biggest piece free: " .. kb(m.largest))
end
-- ANCHOR_END: memory

function app.start()
  pda.title("Room")
  pda.progress {id = BAR, x = 8, y = 28, w = 224, h = 12}
  pda.label {id = USED, x = 8, y = 48, w = 224, text = ""}
  pda.label {id = PEAK, x = 8, y = 64, w = 224, text = ""}
  pda.label {id = LARGEST, x = 8, y = 80, w = 224, text = ""}
  pda.button {id = TAKE, x = 8, y = 104, text = "Take 256 KB"}
  pda.button {id = FREE, x = 100, y = 104, text = "Let Go"}
  collectgarbage()
  show()
end

function app.control(id)
  if id == TAKE then
    kept[#kept + 1] = string.rep("x", 256 * 1024 - 32)
  elseif id == FREE then
    kept = {}
  end
  collectgarbage() -- count only what is really kept
  show()
end

return app
