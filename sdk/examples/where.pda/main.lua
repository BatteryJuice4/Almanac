-- Where: the device's position from the GPS module, and how far it is from a place you
-- marked. The SDK example for pda.location() (revision 6, docs/gps.md).

local ID_MARK = 1
local MENU_ABOUT = 10

local app = {}
local here      -- the last fix (a table), false while searching, nil without a module
local heard = 0 -- satellites heard while searching
local mark      -- {lat, lon} marked with the button

-- Great-circle distance in metres.
local function distance(lat1, lon1, lat2, lon2)
  local r, k = 6371008.8, math.pi / 180
  local dlat, dlon = (lat2 - lat1) * k, (lon2 - lon1) * k
  local a = math.sin(dlat / 2) ^ 2 + math.cos(lat1 * k) * math.cos(lat2 * k) * math.sin(dlon / 2) ^ 2
  return 2 * r * math.atan(math.sqrt(a), math.sqrt(1 - a))
end

local function centred(y, s, font)
  pda.text((pda.SCREEN_W - pda.text_width(s, font)) // 2, y, s, font)
end

function app.start()
  pda.title("Where")
  pda.button{id = ID_MARK, x = 70, y = 200, w = 100, h = 20, text = "Mark Here"}
  pda.menu{{"Options", {MENU_ABOUT, "About Where"}}}
  local saved = pda.read("mark.txt")
  if saved then
    local lat, lon = saved:match("^(%S+) (%S+)")
    if tonumber(lat) and tonumber(lon) then
      mark = {tonumber(lat), tonumber(lon)}
    end
  end
  app.timer()
end

-- ANCHOR: timer
function app.timer()
  if pda.API_REVISION >= 6 then
    here, heard = pda.location()   -- a table, false while searching, nil: no module
  end
  app.draw()
  pda.timer(1000)
end
-- ANCHOR_END: timer

function app.draw()
  pda.fill_rect(0, 20, pda.SCREEN_W, 175, pda.BG)
  if pda.API_REVISION < 6 then
    centred(80, "This system has no location.", "bold")
  elseif here == nil then
    centred(80, "No GPS module", "bold")
    centred(100, "Plug one in to see where you are.")
  elseif not here then
    centred(80, "Searching...", "bold")
    centred(100, string.format("%d satellites heard", heard or 0))
  else
    centred(40, string.format("%.5f, %.5f", here.lat, here.lon), "large")
    local alt = here.alt and string.format(", %d m up", math.floor(here.alt + 0.5)) or ""
    centred(70, string.format("%s fix, %d satellites%s", here.fix:upper(), here.sats, alt))
    if mark then
      local d = distance(mark[1], mark[2], here.lat, here.lon)
      local text = d < 1000 and string.format("%d m", math.floor(d + 0.5))
                   or string.format("%.2f km", d / 1000)
      centred(110, "From the mark:")
      centred(130, text, "large")
    else
      centred(120, "Tap Mark Here to measure from here.")
    end
  end
end

function app.control(id)
  if id == ID_MARK and here then
    mark = {here.lat, here.lon}
    pda.write("mark.txt", string.format("%.7f %.7f", mark[1], mark[2]))
    app.draw()
  elseif id == ID_MARK then
    pda.alert("Where", "Wait for a fix first.")
  end
end

function app.menu(id)
  if id == MENU_ABOUT then
    pda.alert("About Where", "Shows your position from the GPS module and the distance from a marked place.")
  end
end

return app
