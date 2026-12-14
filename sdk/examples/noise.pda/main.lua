-- Noise: how loud it is, and the pitch of a steady tone (pda.h revision 39): the microphone,
-- a place chosen by typing part of its name, and the device kept on while it listens.
local app = {}

local places = {"Kitchen", "Living room", "Bedroom", "Workshop", "Garden", "Street", "Café",
                "Library", "Train", "Bus", "Office", "Garage", "Cellar", "Attic", "Bathroom"}
local PLACE, GO, METER, LOUD, PITCH = 1, 2, 3, 4, 5
local place = "Kitchen"
local listening = false
local loudest = 0

-- The pitch of 2048 samples: how often the wave comes up through zero, counted only after
-- it was well below (so the overtones' small wiggles don't count).
local BLOCK = "<" .. ("i2"):rep(64) -- 64 samples at a time: far quicker than one by one

local function pitch(s)
  local low, first, last, n = false, nil, nil, 0
  local before = 0
  for start = 0, #s // 2 - 64, 64 do
    local t = {string.unpack(BLOCK, s, start * 2 + 1)}
    for k = 1, 64 do
      local v = t[k]
      if v < -800 then
        low = true
      elseif low and v >= 0 then
        low = false
        local at = start + k - v / (v - before) -- between the two samples
        first = first or at
        if last then n = n + 1 end
        last = at
      end
      before = v
    end
  end
  return n > 3 and 16000 * n / (last - first) or nil
end

local function show(hz)
  pda.set(METER, pda.mic_level())
  pda.set(LOUD, "Loudest: " .. loudest)
  pda.set(PITCH, hz and string.format("%.0f Hz", hz) or "-")
end

-- ANCHOR: listen
local function listen(on)
  if on then
    local ok, why = pda.mic_open()
    if not ok then
      pda.alert("Noise", "Can't listen: " .. why .. ".")
      on = false
    end
  else
    pda.mic_close()
  end
  listening, loudest = on, 0
  pda.stay_awake(on) -- nobody taps while it listens
  pda.set(GO, on and "Stop" or "Listen")
  show(nil)
end
-- ANCHOR_END: listen

function app.start()
  pda.title("Noise")
  pda.label {id = 10, x = 8, y = 26, text = "Place:"}
  pda.button {id = PLACE, x = 50, y = 24, w = 130, text = place}
  pda.progress {id = METER, x = 8, y = 56, w = 224, h = 16}
  pda.label {id = LOUD, x = 8, y = 80, w = 120, text = "Loudest: 0"}
  pda.label {id = PITCH, x = 130, y = 80, w = 102, text = "-", align = "right"}
  pda.button {id = GO, x = 8, y = 216, w = 70, text = "Listen"}
end

function app.control(id)
  if id == PLACE then
    -- ANCHOR: find
    local n, typed = pda.choose_find("Place", places, {hint = "Place", other = "New"})
    if n == "other" and typed ~= "" then
      table.insert(places, typed)
      n = #places
    end
    -- ANCHOR_END: find
    if math.type(n) then
      place = places[n]
      pda.set(PLACE, place)
    end
  elseif id == GO then
    listen(not listening)
  end
end

-- ANCHOR: mic
-- About 16 times a second while the microphone is on.
function app.mic(waiting, why)
  if not waiting then
    listen(false)
    pda.alert("Noise", "It stopped: " .. why .. ".")
  elseif waiting >= 2048 then
    loudest = math.max(loudest, pda.mic_level())
    show(pitch(pda.mic_read(2048)))
  end
end
-- ANCHOR_END: mic

return app
