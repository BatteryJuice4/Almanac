-- Controls: a tour of the controls added in pda.h revision 3, one tab of them at a time.
-- An SDK example: tabs (controls placed on each tab show only with it), date and time
-- selectors, a stepper, a slider driving a progress bar, repeat buttons, an image, a
-- table the app draws with a scroll bar beside it, and a gadget (an area the app draws
-- and handles the pen in). The Basics tab has the original controls: label, field,
-- check box, push buttons, popup, list and button.

local app = {}

local ID_TABS = 1
local ID_DATE_L, ID_DATE, ID_TIME_L, ID_TIME, ID_COUNT_L, ID_COUNT, ID_SAID = 10, 11, 12, 13, 14, 15, 16
local ID_LEVEL_L, ID_LEVEL, ID_BAR, ID_LESS, ID_MORE, ID_PCT, ID_IMAGE = 20, 21, 22, 23, 24, 25, 26
local ID_TABLE, ID_SCROLL, ID_PAD, ID_PAD_L = 30, 31, 32, 33
local ID_NAME_L, ID_NAME, ID_REMIND, ID_LOW, ID_MID, ID_HIGH, ID_EVERY, ID_FRUIT, ID_OK =
  40, 41, 42, 43, 44, 45, 46, 47, 48

-- A 16 x 16 sun: rows of 2 bytes, leftmost pixel in the top bit.
local SUN = {
  0x01, 0x80, 0x21, 0x84, 0x10, 0x08, 0x03, 0xC0, 0x0F, 0xF0, 0x0F, 0xF0, 0x1F, 0xF8, 0xDF, 0xFB,
  0xDF, 0xFB, 0x1F, 0xF8, 0x0F, 0xF0, 0x0F, 0xF0, 0x03, 0xC0, 0x10, 0x08, 0x21, 0x84, 0x01, 0x80,
}

local PLANETS = {
  {"Mercury", "0.39"}, {"Venus", "0.72"}, {"Earth", "1.00"}, {"Mars", "1.52"},
  {"Jupiter", "5.20"}, {"Saturn", "9.54"}, {"Uranus", "19.2"}, {"Neptune", "30.1"},
  {"Ceres", "2.77"}, {"Pluto", "39.5"}, {"Eris", "67.7"},
}
local ROWS_SHOWN = 7

local dots = {}      -- the gadget's taps

local function said(text)
  pda.set(ID_SAID, text)
end

local function level(v)
  pda.set(ID_LEVEL, v)
  pda.set(ID_BAR, v)
  pda.set(ID_PCT, v .. "%")
end

local function draw_pad(id, x, y, w, h)
  pda.rect(x, y, w, h, pda.FRAME)
  for _, d in ipairs(dots) do
    pda.circle(x + d[1], y + d[2], 3, pda.TEXT)
  end
end

local function cell(row, col, x, y, w, h, selected)
  local p = PLANETS[row]
  local fg = selected and pda.SELECT_TEXT or pda.TEXT
  if col == 1 then
    pda.text(x + 2, y + 1, p[1], "std", fg)
  else
    local s = p[2] .. " AU"
    pda.text(x + w - pda.text_width(s) - 4, y + 1, s, "std", fg)
  end
end

function app.start()
  pda.title("Controls")
  pda.tabs{id = ID_TABS, x = 4, y = 18, w = 232, h = 18, items = {"Dates", "Levels", "Table", "Basics"}}

  -- Tab 1: dates, times and a count.
  pda.label{id = ID_DATE_L, x = 10, y = 50, text = "Date:", font = "bold", tabs = ID_TABS, tab = 1}
  pda.datepicker{id = ID_DATE, x = 70, y = 47, w = 90, year = 2026, month = 11, day = 26,
                 tabs = ID_TABS, tab = 1}
  pda.label{id = ID_TIME_L, x = 10, y = 74, text = "Time:", font = "bold", tabs = ID_TABS, tab = 1}
  pda.timepicker{id = ID_TIME, x = 70, y = 71, w = 90, minutes = 14 * 60 + 30, none = true,
                 tabs = ID_TABS, tab = 1}
  pda.label{id = ID_COUNT_L, x = 10, y = 100, text = "Guests:", font = "bold", tabs = ID_TABS, tab = 1}
  pda.stepper{id = ID_COUNT, x = 70, y = 96, w = 50, min = 1, max = 12, value = 4,
              tabs = ID_TABS, tab = 1}
  pda.label{id = ID_SAID, x = 10, y = 136, w = 220, text = "Tap a control.", tabs = ID_TABS, tab = 1}

  -- Tab 2: a slider driving a progress bar, repeat buttons, an image.
  pda.label{id = ID_LEVEL_L, x = 10, y = 50, text = "Level:", font = "bold", tabs = ID_TABS, tab = 2}
  pda.slider{id = ID_LEVEL, x = 60, y = 48, w = 170, min = 0, max = 100, step = 5, value = 40,
             tabs = ID_TABS, tab = 2}
  pda.progress{id = ID_BAR, x = 10, y = 76, w = 220, h = 12, value = 40, tabs = ID_TABS, tab = 2}
  pda.repeatbutton{id = ID_LESS, x = 10, y = 100, w = 30, text = "-", tabs = ID_TABS, tab = 2}
  pda.repeatbutton{id = ID_MORE, x = 46, y = 100, w = 30, text = "+", tabs = ID_TABS, tab = 2}
  pda.label{id = ID_PCT, x = 86, y = 102, w = 50, text = "40%", tabs = ID_TABS, tab = 2}
  pda.image{id = ID_IMAGE, x = 190, y = 96, w = 24, h = 24, width = 16, height = 16,
            bits = string.char(table.unpack(SUN)), tabs = ID_TABS, tab = 2}

  -- Tab 3: a table with a scroll bar, and a gadget.
  local row_h = pda.font_height("std") + 3
  pda.table{id = ID_TABLE, x = 4, y = 44, w = 150, h = ROWS_SHOWN * row_h, rows = #PLANETS,
            cols = 2, row_h = row_h, widths = {80, 0}, cell = cell, tabs = ID_TABS, tab = 3}
  pda.scrollbar{id = ID_SCROLL, x = 156, y = 44, w = 7, h = ROWS_SHOWN * row_h,
                min = 0, max = #PLANETS - ROWS_SHOWN, page = ROWS_SHOWN - 1,
                tabs = ID_TABS, tab = 3}
  pda.link(ID_TABLE, ID_SCROLL)
  pda.label{id = ID_PAD_L, x = 170, y = 44, text = "Tap:", tabs = ID_TABS, tab = 3}
  pda.gadget{id = ID_PAD, x = 170, y = 58, w = 62, h = 62, draw = draw_pad, tabs = ID_TABS, tab = 3}

  -- Tab 4: the original controls.
  local on4 = {tabs = ID_TABS, tab = 4}
  local function t4(spec)
    spec.tabs, spec.tab = on4.tabs, on4.tab
    return spec
  end
  pda.label(t4{id = ID_NAME_L, x = 10, y = 50, text = "Name:", font = "bold"})
  pda.field(t4{id = ID_NAME, x = 60, y = 50, w = 170, text = "Ada", max = 40})
  pda.checkbox(t4{id = ID_REMIND, x = 10, y = 74, text = "Remind me", on = true})
  pda.push(t4{id = ID_LOW, x = 10, y = 98, w = 40, text = "Low", group = 1})
  pda.push(t4{id = ID_MID, x = 51, y = 98, w = 40, text = "Mid", group = 1, on = true})
  pda.push(t4{id = ID_HIGH, x = 92, y = 98, w = 40, text = "High", group = 1})
  pda.popup(t4{id = ID_EVERY, x = 150, y = 98, w = 80, items = {"Daily", "Weekly", "Monthly"}})
  pda.list(t4{id = ID_FRUIT, x = 10, y = 124, w = 100, h = 56,
              items = {"Apples", "Pears", "Plums", "Figs", "Dates"}, sel = 2})
  pda.button(t4{id = ID_OK, x = 150, y = 160, w = 50, text = "OK"})
end

function app.pen_down(x, y, id)
  if id == ID_PAD then
    local r = {x - 170, y - 58}
    dots[#dots + 1] = r
    if #dots > 8 then table.remove(dots, 1) end
    pda.set(ID_PAD) -- redraw it
  end
end

function app.control(id, value, col)
  if id == ID_DATE then
    said(string.format("Date: %d-%02d-%02d", value.year, value.month, value.day))
  elseif id == ID_TIME then
    said(value and string.format("Time: %d:%02d", value // 60, value % 60) or "No time")
  elseif id == ID_COUNT then
    said("Guests: " .. value)
  elseif id == ID_LEVEL then
    level(value)
  elseif id == ID_LESS or id == ID_MORE then
    local v = pda.get(ID_LEVEL) + (id == ID_MORE and 1 or -1)
    level(math.max(0, math.min(100, v)))
  elseif id == ID_OK then
    local every = {"daily", "weekly", "monthly"}
    pda.alert("OK", pda.get(ID_NAME) .. ", " .. every[pda.get(ID_EVERY)] .. ", " ..
              ({"Apples", "Pears", "Plums", "Figs", "Dates"})[pda.get(ID_FRUIT) or 1] ..
              (pda.get(ID_REMIND) and ", with a reminder." or "."), "OK")
  elseif id == ID_TABLE then
    pda.alert(PLANETS[value][1], PLANETS[value][1] .. " is " .. PLANETS[value][2] ..
              " AU from the Sun.", "OK")
  end
end

return app
