-- Pulse: Bluetooth LE devices (pda.h revision 50). Finds heart-rate bands (the standard Heart
-- Rate service, 180d), connects to the one chosen, reads its battery level (180f / 2a19),
-- subscribes to the heart rate (2a37) and resets its count of energy (2a39).
local app = {}

local LOOK, LIST, STATUS, RATE, BATTERY, RESET, LEAVE = 1, 2, 3, 4, 5, 6, 7
local HEART, BATT = "180d", "180f"
local devices = {}

local function say(text) pda.set(STATUS, text) end

local function connected(on)
  pda.show(RESET, on)
  pda.show(LEAVE, on)
  pda.show(LIST, not on)
  pda.show(LOOK, not on)
  pda.fill_rect(0, 17, pda.SCREEN_W, pda.SCREEN_H - 17, pda.BG)
  pda.draw_controls()
end

-- ANCHOR: ble
-- Beats a minute from a Heart Rate Measurement: a flags byte, then 8 or 16 bits.
local function bpm(bytes)
  local flags = bytes:byte(1)
  if flags & 1 == 1 then return string.unpack("<I2", bytes, 2) end
  return bytes:byte(2)
end

function app.ble(what, a, b)
  if what == "scanned" then
    devices = pda.ble_devices()
    local rows = {}
    for i, d in ipairs(devices) do
      rows[i] = (d.name ~= "" and d.name or d.addr) .. "  " .. d.rssi .. " dBm"
    end
    pda.items(LIST, rows)
    say(#devices == 0 and "No bands near." or "Tap a band to connect.")
  elseif what == "connected" then
    if a then return say("Could not connect: " .. a .. ".") end
    connected(true)
    say("Connected.")
    pda.ble_read(BATT, "2a19") -- one thing at a time: the next when it answers
  elseif what == "read" then
    if a then pda.set(BATTERY, "Battery: " .. a:byte(1) .. "%") end
    pda.ble_subscribe(HEART, "2a37")
  elseif what == "subscribed" then
    say(a and ("No heart rate: " .. a .. ".") or "Listening to your heart.")
  elseif what == "value" then
    pda.set(RATE, bpm(a) .. " bpm")
  elseif what == "written" then
    say(a and ("Not reset: " .. a .. ".") or "Energy count reset.")
  elseif what == "gone" then
    connected(false)
    pda.set(RATE, "")
    pda.set(BATTERY, "")
    say("The band went away.")
  end
end
-- ANCHOR_END: ble

function app.start()
  pda.title("Pulse")
  pda.button{id = LOOK, x = 8, y = 26, text = "Look for Bands"}
  pda.list{id = LIST, x = 8, y = 52, w = 224, h = 70, items = {}}
  pda.label{id = STATUS, x = 8, y = 130, w = 224, text = "Tap Look for Bands."}
  pda.label{id = RATE, x = 8, y = 154, w = 224, font = "large", text = ""}
  pda.label{id = BATTERY, x = 8, y = 180, w = 224, text = ""}
  pda.button{id = RESET, x = 8, y = 216, text = "Reset Energy"}
  pda.button{id = LEAVE, x = 112, y = 216, text = "Disconnect"}
  connected(false)
end

function app.control(id, value)
  if id == LOOK then
    local ok, why = pda.ble_scan(HEART) -- only devices with the Heart Rate service
    say(ok and "Looking..." or ("Can't look: " .. why .. "."))
  elseif id == LIST and devices[value] then
    local ok, why = pda.ble_connect(devices[value].addr)
    say(ok and "Connecting..." or ("Can't connect: " .. why .. "."))
  elseif id == RESET then
    pda.ble_write(HEART, "2a39", "\1") -- the Heart Rate Control Point: 1 resets
  elseif id == LEAVE then
    pda.ble_disconnect()
    app.ble("gone")
  end
end

return app
