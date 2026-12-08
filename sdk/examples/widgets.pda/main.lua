-- Widgets: the controls of pda.h revision 9, one tab of them at a time.
-- An SDK example: charts, a month calendar, keypads, system icons, and the new label,
-- field and list styles (badges, dividers, group boxes, big digits, search, details).

local app = {}

local ID_TABS, ID_SAID = 1, 2
-- Charts tab
local ID_LINE, ID_BARS, ID_DOTS, ID_SPARK, ID_SPARK_L, ID_MORE = 10, 11, 12, 13, 14, 15
-- Month tab
local ID_MONTH, ID_DAY_L = 20, 21
-- Keypad tab
local ID_ENTRY, ID_PAD, ID_DIGITS, ID_PHONE, ID_HEX = 30, 31, 32, 33, 34
-- More tab
local ID_GROUP, ID_MAIL, ID_MAIL_N, ID_ALARM, ID_ALARM_N, ID_WIFI, ID_DOT = 40, 41, 42, 43, 44, 45, 46
local ID_TIME, ID_RULE, ID_FIND, ID_INFO, ID_DOTTED = 47, 48, 49, 50, 51

-- A week of readings; More adds one and drops the oldest.
local temps = {12, 14, 13, 17, 19, 18, 21, 20, 16, 15, 18, 22}
local rain = {3, 0, 1, 6, 2, 0, 0, 4}
local seed = 7

-- Days in December 2026 with something on (marked days in the calendar).
local busy = {[3] = true, [8] = true, [14] = true, [24] = true, [25] = true, [31] = true}

local INFO = {
  "Name\tAda Lovelace", "Phone\t555-0142", "Email\tada@example.org",
  "Born\t10 Dec 1815", "Notes\tFirst programmer",
}

local st = {entry = "", pad = ID_DIGITS, year = 2026, month = 12, day = 8}
local shown = {}

local function said(text)
  pda.set(ID_SAID, text)
end

local function add(make, spec)
  make(spec)
  shown[#shown + 1] = spec.id
end

local tabs = {}

-- Charts: one set of numbers as a line, as bars and as dots, and a small spark line.
tabs[1] = function()
  -- ANCHOR: charts
  add(pda.chart, {id = ID_LINE, x = 8, y = 42, w = 108, h = 70, values = temps})
  add(pda.chart, {id = ID_BARS, x = 124, y = 42, w = 108, h = 70, values = rain, style = "bar"})
  add(pda.chart, {id = ID_DOTS, x = 8, y = 120, w = 108, h = 70, values = temps, style = "dots",
                  min = 0, max = 30})
  add(pda.chart, {id = ID_SPARK, x = 124, y = 124, w = 60, h = 16, values = temps, style = "spark"})
  -- ANCHOR_END: charts
  add(pda.label, {id = ID_SPARK_L, x = 190, y = 125, text = temps[#temps] .. " C"})
  add(pda.button, {id = ID_MORE, x = 124, y = 170, w = 108, text = "Next reading"})
end

-- Month: a calendar with the busy days marked.
tabs[2] = function()
  -- ANCHOR: month
  add(pda.month, {id = ID_MONTH, x = 8, y = 40, w = 224, h = 150,
                  year = st.year, month = st.month, day = st.day})
  -- ANCHOR_END: month
  if st.year == 2026 and st.month == 12 then
    for d in pairs(busy) do
      pda.checked(ID_MONTH, d, true)
    end
  end
  add(pda.label, {id = ID_DAY_L, x = 8, y = 196, w = 224, text = "Bold days have events."})
end

-- Keypad: a field and a keypad that types into it, in three layouts.
tabs[3] = function()
  add(pda.field, {id = ID_ENTRY, x = 8, y = 44, w = 224, h = 18, text = st.entry, max = 20,
                  style = "boxed"})
  local style = ({[ID_DIGITS] = "digits", [ID_PHONE] = "phone", [ID_HEX] = "hex"})[st.pad]
  -- ANCHOR: keypad
  add(pda.keypad, {id = ID_PAD, x = 8, y = 70, w = 150, h = 140, style = style})
  -- ANCHOR_END: keypad
  for i, b in ipairs({{ID_DIGITS, "Digits"}, {ID_PHONE, "Phone"}, {ID_HEX, "Hex"}}) do
    add(pda.push, {id = b[1], x = 166, y = 70 + (i - 1) * 24, w = 66, text = b[2], group = 1,
                   on = st.pad == b[1]})
  end
  pda.focus(ID_ENTRY)
end

-- More: a group box of icons with badges, big digits, dividers, search and details.
tabs[4] = function()
  -- ANCHOR: more
  add(pda.label, {id = ID_GROUP, x = 8, y = 40, w = 130, h = 44, text = "Inbox", style = "group"})
  add(pda.icon, {id = ID_MAIL, x = 16, y = 58, icon = "mail"})
  add(pda.label, {id = ID_MAIL_N, x = 34, y = 56, w = 20, h = 12, text = "3", style = "badge"})
  add(pda.icon, {id = ID_ALARM, x = 62, y = 58, icon = "alarm"})
  add(pda.label, {id = ID_ALARM_N, x = 80, y = 56, w = 20, h = 12, text = "12", style = "badge"})
  add(pda.icon, {id = ID_WIFI, x = 106, y = 58, icon = "wifi"})
  add(pda.label, {id = ID_DOT, x = 124, y = 56, w = 8, h = 8, style = "badge"})
  add(pda.label, {id = ID_TIME, x = 146, y = 44, w = 86, h = 36, text = "12:45",
                  style = "digits", align = "center"})
  add(pda.label, {id = ID_RULE, x = 8, y = 88, w = 224, h = 14, text = "Contact", style = "divider"})
  add(pda.field, {id = ID_FIND, x = 8, y = 104, w = 224, h = 18, max = 30, style = "search"})
  add(pda.list, {id = ID_INFO, x = 8, y = 126, w = 224, h = 80, items = INFO, style = "details"})
  add(pda.label, {id = ID_DOTTED, x = 8, y = 206, w = 224, h = 10, style = "dotted"})
  -- ANCHOR_END: more
end

local function open_tab(t)
  for _, id in ipairs(shown) do
    if id == ID_ENTRY then st.entry = pda.get(ID_ENTRY) end
    pda.remove(id)
  end
  shown = {}
  pda.fill_rect(0, 37, 240, 180, pda.BG)
  tabs[t]()
  pda.draw_controls()
end

function app.start()
  pda.title("Widgets")
  pda.tabs{id = ID_TABS, x = 4, y = 18, w = 232, h = 18, items = {"Charts", "Month", "Keypad", "More"}}
  pda.label{id = ID_SAID, x = 4, y = 218, w = 232, h = 18, text = "Tap a control.", style = "reversed"}
  tabs[1]()
end

-- The next reading: a made-up number, the same every run.
local function next_reading()
  seed = (seed * 37 + 11) % 101
  local t = temps[#temps] + seed % 7 - 3
  table.remove(temps, 1)
  temps[#temps + 1] = t
  table.remove(rain, 1)
  rain[#rain + 1] = seed % 8
  for _, id in ipairs({ID_LINE, ID_DOTS, ID_SPARK}) do
    pda.set(id, temps)
  end
  pda.set(ID_BARS, rain)
  pda.set(ID_SPARK_L, t .. " C")
  said("Latest: " .. t .. " C, rain " .. rain[#rain] .. " mm.")
end

function app.control(id, value)
  if id == ID_TABS then open_tab(value)
  elseif id == ID_MORE then next_reading()
  elseif id == ID_MONTH then
    st.year, st.month, st.day = value.year, value.month, value.day
    if value.moved then
      said(string.format("%d-%02d", value.year, value.month))
      if value.year == 2026 and value.month == 12 then
        for d in pairs(busy) do
          pda.checked(ID_MONTH, d, true)
        end
      end
    else
      local d = value.day
      said(string.format("%d-%02d-%02d%s", value.year, value.month, d,
                         (value.year == 2026 and value.month == 12 and busy[d]) and ": busy" or ""))
    end
  elseif id == ID_DIGITS or id == ID_PHONE or id == ID_HEX then
    st.pad = id
    pda.style(ID_PAD, ({[ID_DIGITS] = "digits", [ID_PHONE] = "phone", [ID_HEX] = "hex"})[id])
    pda.focus(ID_ENTRY)
  elseif id == ID_ENTRY then
    said("Typed: " .. pda.get(ID_ENTRY))
  elseif id == ID_FIND then
    local q = pda.get(ID_FIND)
    said(q == "" and "Search cleared." or "Search: " .. q)
  end
end

return app
