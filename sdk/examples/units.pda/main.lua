-- Units: converts lengths, weights, volumes, areas, speeds and temperatures. Write a
-- number (or tap the keypad), pick the units, and the answer follows as you type.
-- An SDK example: popups, a text field, a keypad of buttons, drawing, and a file to
-- remember the last conversion (state.txt in the app's folder).

local ID_KIND, ID_AMOUNT, ID_FROM, ID_TO, ID_SWAP = 1, 2, 3, 4, 5
local ID_KEY = 10                 -- keypad buttons: ID_KEY + 1 ..
local MENU_SWAP, MENU_ABOUT = 30, 31

-- Each unit: a name and its size in the kind's base unit (metre, gram, litre, square
-- metre, metre a second). Temperatures convert with functions instead.
local KINDS = {
  {name = "Length", units = {
    {"millimetres", 0.001}, {"centimetres", 0.01}, {"metres", 1}, {"kilometres", 1000},
    {"inches", 0.0254}, {"feet", 0.3048}, {"yards", 0.9144}, {"miles", 1609.344},
    {"nautical mi", 1852}}},
  {name = "Weight", units = {
    {"milligrams", 0.001}, {"grams", 1}, {"kilograms", 1000}, {"tonnes", 1e6},
    {"ounces", 28.349523125}, {"pounds", 453.59237}, {"stone", 6350.29318}}},
  {name = "Volume", units = {
    {"millilitres", 0.001}, {"litres", 1}, {"teaspoons", 0.00492892159375},
    {"tablespoons", 0.01478676478125}, {"fl oz (US)", 0.0295735295625},
    {"cups (US)", 0.2365882365}, {"pints (US)", 0.473176473}, {"gallons (US)", 3.785411784},
    {"pints (UK)", 0.56826125}, {"gallons (UK)", 4.54609}}},
  {name = "Area", units = {
    {"sq cm", 0.0001}, {"sq metres", 1}, {"hectares", 10000}, {"sq km", 1e6},
    {"sq inches", 0.00064516}, {"sq feet", 0.09290304}, {"acres", 4046.8564224},
    {"sq miles", 2589988.110336}}},
  {name = "Speed", units = {
    {"km/h", 1 / 3.6}, {"m/s", 1}, {"mph", 0.44704}, {"knots", 1852 / 3600}}},
  {name = "Temperature", units = {
    {"Celsius", function(v) return v end, function(c) return c end},
    {"Fahrenheit", function(v) return (v - 32) * 5 / 9 end, function(c) return c * 9 / 5 + 32 end},
    {"Kelvin", function(v) return v - 273.15 end, function(c) return c + 273.15 end}}},
}

local kind, from, to = 1, 3, 6        -- metres to feet to start with
local KEYS = {"7", "8", "9", "<", "4", "5", "6", "C", "1", "2", "3", "-", "0", ".", "Swap"}

local function names(k)
  local t = {}
  for i, u in ipairs(KINDS[k].units) do t[i] = u[1] end
  return t
end

local function kind_names()
  local t = {}
  for i, k in ipairs(KINDS) do t[i] = k.name end
  return t
end

-- Converts v from unit a to unit b of the current kind.
local function convert(v, a, b)
  local ua, ub = KINDS[kind].units[a], KINDS[kind].units[b]
  if type(ua[2]) == "function" then return ub[3](ua[2](v)) end
  return v * ua[2] / ub[2]
end

-- Up to 7 significant digits, without trailing zeros; big and tiny numbers with an
-- exponent.
local function format(v)
  if v ~= v or v == math.huge or v == -math.huge then return "?" end
  if v == 0 then return "0" end
  local a = math.abs(v)
  local s
  if a >= 1e9 or a < 1e-4 then
    s = string.format("%.4e", v):gsub("%.?0+e", "e"):gsub("e%+?(-?)0*(%d)", "e%1%2")
  else
    local digits = math.max(0, 6 - math.floor(math.log(a, 10)))
    s = string.format("%." .. digits .. "f", v)
    if s:find("%.") then s = s:gsub("0+$", ""):gsub("%.$", "") end
  end
  return s
end

local result = ""

local function update()
  local v = tonumber(pda.get(ID_AMOUNT))
  result = v and format(convert(v, from, to)) or ""
  pda.fill_rect(4, 72, 130, 26, pda.BG)
  local w = pda.text_width(result, "large")
  local font = w <= 126 and "large" or "bold"
  w = pda.text_width(result, font)
  pda.text(math.max(8, 132 - w), font == "large" and 74 or 80, result, font, pda.TEXT)
  pda.line(8, 99, 132, 99, pda.FIELD_LINE)
end

local function save()
  pda.write("state.txt", kind .. " " .. from .. " " .. to .. " " .. (pda.get(ID_AMOUNT) or ""))
end

local function set_kind(k, f, t)
  kind = k
  local n = #KINDS[k].units
  from, to = math.min(f or 1, n), math.min(t or 2, n)
  pda.items(ID_FROM, names(k))
  pda.items(ID_TO, names(k))
  pda.set(ID_FROM, from)
  pda.set(ID_TO, to)
  pda.set(ID_KIND, k)
end

local function press(key)
  local s = pda.get(ID_AMOUNT) or ""
  if key == "<" then
    s = s:sub(1, -2)
  elseif key == "C" then
    s = ""
  elseif key == "-" then
    s = s:sub(1, 1) == "-" and s:sub(2) or "-" .. s
  elseif key == "." then
    if not s:find("%.") then s = (s == "" or s == "-") and s .. "0." or s .. "." end
  elseif key == "Swap" then
    from, to = to, from
    pda.set(ID_FROM, from)
    pda.set(ID_TO, to)
    if result ~= "" and result ~= "?" then s = result end
  elseif #s < 12 then
    s = (s == "0" and "" or s == "-0" and "-" or s) .. key
  end
  pda.set(ID_AMOUNT, s)
  update()
end

local app = {}

function app.start()
  pda.title("Units")
  pda.popup{id = ID_KIND, x = 8, y = 22, w = 120, items = kind_names(), sel = 1}
  pda.field{id = ID_AMOUNT, x = 8, y = 48, w = 124, text = "1", max = 12}
  pda.popup{id = ID_FROM, x = 140, y = 48, w = 96, items = names(1), sel = from}
  pda.popup{id = ID_TO, x = 140, y = 80, w = 96, items = names(1), sel = to}
  for i, k in ipairs(KEYS) do
    local col, row = (i - 1) % 4, (i - 1) // 4
    local w = k == "Swap" and 108 or 52
    pda.button{id = ID_KEY + i, x = 8 + col * 58, y = 112 + row * 27, w = w, h = 22,
               text = k == "<" and "Del" or k}
  end
  pda.menu{
    {"Edit", {MENU_SWAP, "Swap Units", "S"}},
    {"Options", {MENU_ABOUT, "About Units"}},
  }
  local k, f, t, amount = (pda.read("state.txt") or ""):match("^(%d+) (%d+) (%d+) ?(.*)$")
  k = tonumber(k)
  if k and KINDS[k] then
    set_kind(k, tonumber(f), tonumber(t))
    pda.set(ID_AMOUNT, amount)
  end
end

function app.draw()
  update()
end

function app.control(id, value)
  if id == ID_KIND then
    if value ~= kind then set_kind(value, 1, 2) end
  elseif id == ID_FROM then
    from = value
  elseif id == ID_TO then
    to = value
  elseif id > ID_KEY and id <= ID_KEY + #KEYS then
    press(KEYS[id - ID_KEY])
    return
  end
  update()   -- also after the field changes (written or typed digits)
end

function app.menu(id)
  if id == MENU_SWAP then
    press("Swap")
  elseif id == MENU_ABOUT then
    pda.alert("About Units", "Converts lengths, weights, volumes, areas, speeds and "
              .. "temperatures. US and UK measures differ: pick the one you mean. An "
              .. "example app for the Almanac SDK.")
  end
end

function app.stop()
  save()
end

return app
