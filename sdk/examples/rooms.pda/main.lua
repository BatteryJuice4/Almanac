-- Rooms: tiles (pda.h revision 67), a pretend house's lights and switches. Tap a tile to turn
-- it on or off; hold one to see its details. The heating's tile shows a temperature, the blinds
-- open and close, and the porch light can't be used while it is daytime (dim).
local app = {}

local GRID, ALL_OFF, SAID = 1, 2, 3

local things = {
  {name = "Kitchen", icon = "bulb", on = true},
  {name = "Living room", icon = "bulb", on = false},
  {name = "Kettle", icon = "plug", on = false},
  {name = "Heating", icon = "thermometer", on = true, temp = 20.5},
  {name = "Blinds", icon = "blinds", on = false},
  {name = "Fan", icon = "fan", on = false},
  {name = "Front door", icon = "door", on = true},
  {name = "Porch light", icon = "bulb", on = false, dim = true},
  {name = "Music", icon = "play", on = false},
  {name = "Everything", icon = "power", on = false},
}

local function state_of(t)
  if t.temp then
    return string.format("%.1f °C", t.temp) .. (t.on and "" or " off")
  elseif t.icon == "blinds" then
    return t.on and "Open" or "Closed"
  elseif t.icon == "door" then
    return t.on and "Locked" or "Unlocked"
  elseif t.dim then
    return "Daytime"
  end
  return t.on and "On" or "Off"
end

local function tile_of(t)
  return {name = t.name, state = state_of(t), icon = t.icon, on = t.on, dim = t.dim}
end

function app.start()
  pda.title("Rooms")
  local tiles = {}
  for i, t in ipairs(things) do
    tiles[i] = tile_of(t)
  end
  -- ANCHOR: tiles
  pda.tiles{id = GRID, x = 0, y = 18, w = 240, h = 174, cols = 2, tiles = tiles}
  -- ANCHOR_END: tiles
  pda.button{id = ALL_OFF, x = 4, y = 198, text = "All off"}
  pda.label{id = SAID, x = 4, y = 222, w = 232, text = "Tap to switch; hold for details."}
end

-- ANCHOR: control
function app.control(id, tile, how)
  if id == GRID then
    local t = things[tile]
    if how == "hold" then
      pda.set(SAID, t.name .. ": " .. state_of(t) .. ".")
      return
    end
    t.on = not t.on
    pda.tiles_set(GRID, tile, tile_of(t))
    pda.set(SAID, t.name .. " " .. state_of(t):lower() .. ".")
  elseif id == ALL_OFF then
    for i, t in ipairs(things) do
      if t.icon ~= "door" and t.on then
        t.on = false
        pda.tiles_set(GRID, i, tile_of(t))
      end
    end
    pda.set(SAID, "All off.")
  end
end
-- ANCHOR_END: control

return app
