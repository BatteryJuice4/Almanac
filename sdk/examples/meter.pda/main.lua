-- Meter: voltages, a chart and a CSV log from the Maker module's four analog inputs, and
-- its eight I/O pins (docs/maker.md). The SDK example for driving a module's own chips
-- with pda.h revision 7: pda.module(), pda.module_data(), pda.i2c() and the module()
-- callback. The chips' driver is maker.lua.

local maker = require("maker")

local app = {}

local ID_TABS, ID_RANGE_L, ID_RANGE = 1, 2, 3
local ID_SHOW_L, ID_SHOW, ID_EVERY_L, ID_EVERY, ID_LOG = 10, 11, 12, 13, 14
local ID_PINS = 20
local MENU_CLEAR, MENU_ABOUT = 30, 31

local TICK = 100       -- ms between conversions: each input is read every 4 ticks
local RANGES = {"Auto", "4.1 V", "2.0 V", "1.0 V", "0.5 V", "0.25 V"}
local EVERY = {{"0.5 s", 500}, {"1 s", 1000}, {"10 s", 10000}, {"1 min", 60000}}
local MAX_ROWS = 5000  -- log rows in one file
local GX, GY, GW, GH = 34, 62, 200, 130 -- the chart
local STEP = 3                          -- pixels between its points

local present = false  -- a Maker module is in
local tab = 1
local volts = {}       -- the latest reading of each input (scaled), or nil
local over = {}        -- that reading hit the end of its range
local range_of = {2, 2, 2, 2} -- the ADS1115 range each input was last read on
local conv = nil       -- {ch, r}: the conversion under way
local next_ch = 1
local points = {}      -- the chart: the shown input's readings, oldest first
local last_sample = 0  -- pda.millis() of the last chart point / log row
local log = nil        -- {name, rows = {...}, saved}
local pin_dir, pin_out, pin_in = 0xFF, 0x00, 0xFF -- TCA9534: inputs, outputs low

local function fmt(v, ch)
  if v == nil then return "--" end
  if over[ch] then return string.format(v < 0 and "< %.2f V" or "> %.2f V", v) end
  local a = math.abs(v)
  return string.format(a < 10 and "%.3f V" or a < 100 and "%.2f V" or "%.1f V", v)
end

-- The range to read input ch on next: the user's, or the smallest that holds the last
-- reading with room to spare (never 6.1 V: the pins stay within 3.3 V).
local function next_range(ch)
  local pick = pda.get(ID_RANGE) or 1
  if pick > 1 then return pick end
  local last = volts[ch]
  if last == nil or over[ch] then return 2 end
  local pin = math.abs(last) / maker.scale(ch)
  for r = 6, 2, -1 do
    if pin * 1.15 < maker.RANGES[r] then return r end
  end
  return 2
end

local function centred(y, s, font)
  pda.text((pda.SCREEN_W - pda.text_width(s, font)) // 2, y, s, font)
end

-- ---- Drawing ----------------------------------------------------------------------------

local function draw_volts()
  pda.fill_rect(0, 40, pda.SCREEN_W, 150, pda.BG)
  local lh = 36
  for ch = 1, 4 do
    local y = 44 + (ch - 1) * lh
    pda.text(10, y + 2, maker.label(ch), "bold")
    if volts[ch] then -- the range it was read on, as volts at the input
      local r = maker.RANGES[range_of[ch]] * maker.scale(ch)
      pda.text(10, y + 17, string.format(r < 10 and "%.2f V range" or "%.0f V range", r), "small")
    end
    local s = fmt(volts[ch], ch)
    pda.text(226 - pda.text_width(s, "large"), y + 4, s, "large")
    if ch < 4 then pda.line(10, y + lh - 4, 230, y + lh - 4, pda.FRAME) end
  end
end

local function draw_chart()
  pda.fill_rect(0, GY - 6, pda.SCREEN_W, GH + 12, pda.BG)
  pda.rect(GX, GY, GW, GH, pda.FRAME)
  if #points == 0 then
    centred(GY + GH // 2 - 6, "Waiting for readings...")
    return
  end
  local lo, hi = math.huge, -math.huge
  for _, v in ipairs(points) do lo, hi = math.min(lo, v), math.max(hi, v) end
  if hi - lo < 0.01 then lo, hi = lo - 0.005, hi + 0.005 end
  local pad = (hi - lo) * 0.1
  lo, hi = lo - pad, hi + pad
  pda.text(2, GY, string.format("%.2f", hi), "small")
  pda.text(2, GY + GH - pda.font_height("small"), string.format("%.2f", lo), "small")
  local function py(v) return GY + GH - 2 - math.floor((v - lo) / (hi - lo) * (GH - 4) + 0.5) end
  local px, prev = nil, nil -- from the left; once full it scrolls
  for i, v in ipairs(points) do
    local x, y = GX + 2 + (i - 1) * STEP, py(v)
    if px then pda.line(px, prev, x, y, pda.TEXT) else pda.pixel(x, y, pda.TEXT) end
    px, prev = x, y
  end
end

local function draw_log_status()
  pda.fill_rect(80, 202, 156, 16, pda.BG)
  if log then
    pda.text(84, 204, string.format("%d rows", #log.rows), "small")
  end
end

local function pin_cell(row, col, x, y, w, h, selected)
  local n = row - 1
  local fg = selected and pda.SELECT_TEXT or pda.TEXT
  local input = pin_dir >> n & 1 == 1
  if col == 1 then
    pda.text(x + 4, y + 1, "P" .. n, "bold", fg)
  elseif col == 2 then
    pda.text(x + 4, y + 1, input and "In" or "Out", "std", fg)
  else
    local high = (input and pin_in or pin_out) >> n & 1 == 1
    local s = high and "High" or "Low"
    if input then
      pda.text(x + 4, y + 1, s, "std", fg)
    else -- an output: drawn as a button to tap
      pda.round_rect(x + 2, y, 44, h - 1, 3, fg)
      pda.text(x + 2 + (44 - pda.text_width(s)) // 2, y + 1, s, "std", fg)
    end
  end
end

function app.draw()
  if not present then
    pda.fill_rect(0, 17, pda.SCREEN_W, pda.SCREEN_H - 17, pda.BG)
    centred(90, "No Maker module", "bold")
    centred(110, "Plug one in to measure.")
    return
  end
  if tab == 1 then
    draw_volts()
  elseif tab == 2 then
    draw_chart()
    draw_log_status()
  else
    pda.text(34, 41, "Pin", "bold")
    pda.text(84, 41, "Mode", "bold")
    pda.text(144, 41, "Level", "bold")
    centred(224, "Tap a mode, or an output's level.", "small")
  end
end

-- ---- The module -------------------------------------------------------------------------

local function show_controls(on)
  for _, id in ipairs({ID_TABS, ID_RANGE_L, ID_RANGE, ID_SHOW_L, ID_SHOW, ID_EVERY_L, ID_EVERY,
                       ID_LOG, ID_PINS}) do
    pda.show(id, on)
  end
end

local function stop_log(why)
  if not log then return end
  pda.write(log.name, table.concat(log.rows, "\n") .. "\n")
  local name = log.name
  log = nil
  pda.set(ID_LOG, "Start Log")
  draw_log_status()
  if why then pda.alert("Meter", why .. " The log is in " .. name .. ".") end
end

local function setup()
  present = maker.find()
  conv, next_ch, volts, over = nil, 1, {}, {}
  if present then
    pda.items(ID_SHOW, {maker.label(1), maker.label(2), maker.label(3), maker.label(4)})
    maker.pins_set(pin_dir, pin_out) -- the module starts afresh when it is powered
    pin_in = maker.pins_in() or pin_in
  else
    stop_log("The module was taken out.")
  end
  show_controls(present)
  pda.fill_rect(0, 17, pda.SCREEN_W, pda.SCREEN_H - 17, pda.BG)
  pda.draw_controls()
  app.draw()
end

-- ANCHOR: module
function app.module(what)
  if what == "ready" or what == "removed" then
    setup()
  elseif what == "int" and present then -- an input pin changed
    pin_in = maker.pins_in() or pin_in
    if tab == 3 then pda.set(ID_PINS, nil) end
  end
end
-- ANCHOR_END: module

-- One step: take the finished conversion, start the next.
local function step()
  if conv then
    local v, code = maker.result(conv.r)
    if v then
      local ch = conv.ch
      volts[ch] = v * maker.scale(ch)
      over[ch] = code >= 32767 or code <= -32768
      range_of[ch] = conv.r
      conv = nil
      if ch == 4 and tab == 1 then draw_volts() end
    end
  end
  if not conv then
    local r = next_range(next_ch)
    if maker.start(next_ch, r) then conv = {ch = next_ch, r = r} end
    next_ch = next_ch % 4 + 1
  end
end

local function sample()
  local every = EVERY[pda.get(ID_EVERY) or 2][2]
  local now = pda.millis()
  if now - last_sample < every then return end
  last_sample = now
  local ch = pda.get(ID_SHOW) or 1
  if volts[ch] then
    points[#points + 1] = volts[ch]
    if #points > (GW - 4) // STEP + 1 then table.remove(points, 1) end
    if tab == 2 then draw_chart() end
  end
  if log and volts[1] then
    local d = pda.date()
    local row = {string.format("%04d-%02d-%02d %02d:%02d:%02d", d.year, d.month, d.day, d.hour, d.min, d.sec)}
    for c = 1, 4 do row[#row + 1] = volts[c] and string.format("%.4f", volts[c]) or "" end
    log.rows[#log.rows + 1] = table.concat(row, ",")
    if #log.rows % 10 == 1 then pda.write(log.name, table.concat(log.rows, "\n") .. "\n") end
    if tab == 2 then draw_log_status() end
    if #log.rows > MAX_ROWS then stop_log("The log is full.") end
  end
end

function app.timer()
  if present then
    step()
    sample()
    if tab == 3 and pda.millis() % 1000 < TICK then -- the pins, once a second as well
      local v = maker.pins_in()
      if v and v ~= pin_in then
        pin_in = v
        pda.set(ID_PINS, nil)
      end
    end
  end
  pda.timer(TICK)
end

-- ---- Controls ---------------------------------------------------------------------------

function app.start()
  pda.title("Meter")
  pda.tabs{id = ID_TABS, x = 4, y = 18, w = 232, h = 18, items = {"Volts", "Chart", "Pins"}}

  pda.label{id = ID_RANGE_L, x = 10, y = 208, text = "Range:", font = "bold", tabs = ID_TABS, tab = 1}
  pda.popup{id = ID_RANGE, x = 64, y = 208, w = 80, items = RANGES, tabs = ID_TABS, tab = 1}

  pda.label{id = ID_SHOW_L, x = 6, y = 40, text = "Show:", font = "bold", tabs = ID_TABS, tab = 2}
  pda.popup{id = ID_SHOW, x = 50, y = 40, w = 60, items = {"A0", "A1", "A2", "A3"}, tabs = ID_TABS, tab = 2}
  pda.label{id = ID_EVERY_L, x = 122, y = 40, text = "Every:", font = "bold", tabs = ID_TABS, tab = 2}
  pda.popup{id = ID_EVERY, x = 170, y = 40, w = 64, items = {"0.5 s", "1 s", "10 s", "1 min"},
            sel = 2, tabs = ID_TABS, tab = 2}
  pda.button{id = ID_LOG, x = 6, y = 202, w = 70, text = "Start Log", tabs = ID_TABS, tab = 2}

  local row_h = pda.font_height("std") + 4
  pda.table{id = ID_PINS, x = 30, y = 58, w = 180, h = 8 * row_h, rows = 8, cols = 3,
            row_h = row_h, widths = {50, 60, 0}, cell = pin_cell, tabs = ID_TABS, tab = 3}

  pda.menu{{"Options", {MENU_CLEAR, "Clear Chart"}, {MENU_ABOUT, "About Meter"}}}
  setup()
  pda.timer(TICK)
end

function app.control(id, value, col)
  if id == ID_TABS then -- the system swaps the controls; the drawing is ours to clear
    tab = value
    pda.fill_rect(0, 38, pda.SCREEN_W, pda.SCREEN_H - 38, pda.BG)
    pda.draw_controls()
    app.draw()
  elseif id == ID_SHOW or id == ID_RANGE then -- the chart starts again
    points = {}
    if tab == 2 then draw_chart() end
  elseif id == ID_LOG then
    if log then
      stop_log()
      return
    end
    local d = pda.date()
    log = {name = string.format("log-%04d%02d%02d-%02d%02d%02d.csv", d.year, d.month, d.day,
                                d.hour, d.min, d.sec),
           rows = {"time," .. maker.label(1) .. "," .. maker.label(2) .. "," ..
                   maker.label(3) .. "," .. maker.label(4)}}
    pda.write(log.name, log.rows[1] .. "\n")
    pda.set(ID_LOG, "Stop Log")
    draw_log_status()
  elseif id == ID_PINS then
    local n, bit = value - 1, 1 << (value - 1)
    if col == 2 then     -- In <-> Out
      pin_dir = pin_dir ~ bit
    elseif col == 3 and pin_dir & bit == 0 then -- an output's level
      pin_out = pin_out ~ bit
    end
    maker.pins_set(pin_dir, pin_out)
    pin_in = maker.pins_in() or pin_in
    pda.set(ID_PINS, nil) -- no row stays highlighted
  end
end

function app.menu(id)
  if id == MENU_CLEAR then
    points = {}
    if tab == 2 then draw_chart() end
  elseif id == MENU_ABOUT then
    pda.alert("About Meter", "Measures the Maker module's four inputs (0 to 3.3 V at the pins, more through a divider) and drives its eight pins. Logs are CSV files in the app's folder on the card.")
  end
end

function app.stop()
  stop_log()
end

return app
