-- Styles: the control styles and dialogs of pda.h revision 8, one tab of them at a time.
-- An SDK example: a control's `style` changes how it looks (and sometimes how it acts)
-- without a new kind of control, so every style costs the device nothing extra.

local app = {}

local ID_TABS, ID_SAID = 1, 2
-- Buttons tab
local ID_OK, ID_SQUARE, ID_SMALL, ID_SUN = 10, 11, 12, 13
local ID_DAY, ID_WEEK, ID_MONTH = 14, 15, 16
local ID_S, ID_M, ID_L, ID_WIFI, ID_SOUND = 17, 18, 19, 20, 21
local ID_UP, ID_DOWN, ID_LEFT, ID_RIGHT, ID_POS = 22, 23, 24, 25, 26
-- Text tab
local ID_HEAD, ID_NAME_L, ID_NAME, ID_PASS_L, ID_PASS, ID_AGE_L, ID_AGE = 30, 31, 32, 33, 34, 35, 36
local ID_SHOP, ID_WEEKS, ID_BAR = 37, 38, 39
-- Bars tab
local ID_VOL, ID_TICKS, ID_VALUE, ID_SEG, ID_CHOMP, ID_PLAIN, ID_CHOMP_L = 40, 41, 42, 43, 44, 45, 46
-- Dialogs tab
local ID_ABOUT, ID_PROMPT, ID_SECRET, ID_NUMBER, ID_CHOOSE, ID_WORK, ID_STATUS = 50, 51, 52, 53, 54, 55, 56

-- A 16 x 16 sun: rows of 2 bytes, leftmost pixel in the top bit.
local SUN = string.char(
  0x01, 0x80, 0x21, 0x84, 0x10, 0x08, 0x03, 0xC0, 0x0F, 0xF0, 0x0F, 0xF0, 0x1F, 0xF8, 0xDF, 0xFB,
  0xDF, 0xFB, 0x1F, 0xF8, 0x0F, 0xF0, 0x0F, 0xF0, 0x03, 0xC0, 0x10, 0x08, 0x21, 0x84, 0x01, 0x80)

local SHOPPING = {"Milk", "Bread", "Eggs", "Tea", "Jam"}
local FRUIT = {"Apples", "Pears", "Plums", "Figs", "Dates", "Quinces", "Medlars", "Sloes", "Damsons"}

-- Each tab's controls are made when it opens and removed when another opens (forms held
-- at most 32 controls before pda.h revision 12); what they hold is kept here in between.
local st = {
  view = ID_DAY, size = ID_M, wifi = true, sound = false, x = 0, y = 0,
  name = "Ada", pass = "secret", age = "36", got = {[2] = true}, level = 40,
}
local shown = {} -- the ids of the open tab's controls
local work = nil -- the progress job: its step

local function said(text)
  pda.set(ID_SAID, text)
end

local function add(make, spec)
  make(spec)
  shown[#shown + 1] = spec.id
end

local function level(v)
  st.level = v
  for _, id in ipairs({ID_VOL, ID_TICKS, ID_VALUE, ID_SEG, ID_CHOMP, ID_PLAIN}) do
    pda.set(id, v)
  end
end

local tabs = {}

-- Buttons: the four button styles, a segmented push bar, radios, switches and arrows.
tabs[1] = function()
  -- ANCHOR: buttons
  add(pda.button, {id = ID_OK, x = 8, y = 46, w = 40, text = "OK", style = "default"})
  add(pda.button, {id = ID_SQUARE, x = 56, y = 46, w = 54, text = "Square", style = "square"})
  add(pda.button, {id = ID_SMALL, x = 118, y = 48, w = 44, h = 14, text = "Small", style = "small"})
  add(pda.button, {id = ID_SUN, x = 178, y = 42, w = 54, h = 36, text = "Sun", style = "icon",
                   bits = SUN, width = 16, height = 16})
  for i, b in ipairs({{ID_DAY, "Day"}, {ID_WEEK, "Week"}, {ID_MONTH, "Month"}}) do
    -- segments sit edge to edge, sharing one pixel
    add(pda.push, {id = b[1], x = 8 + (i - 1) * 55, y = 86, w = 56, text = b[2], group = 1,
                   style = "segment", on = st.view == b[1]})
  end
  for _, b in ipairs({{ID_S, 8, "Small"}, {ID_M, 74, "Medium"}, {ID_L, 154, "Large"}}) do
    add(pda.checkbox, {id = b[1], x = b[2], y = 112, text = b[3], group = 2, style = "radio",
                       on = st.size == b[1]})
  end
  add(pda.checkbox, {id = ID_WIFI, x = 8, y = 136, text = "Wi-Fi", style = "switch", on = st.wifi})
  add(pda.checkbox, {id = ID_SOUND, x = 110, y = 136, text = "Sound", style = "switch", on = st.sound})
  add(pda.repeatbutton, {id = ID_UP, x = 30, y = 162, w = 16, h = 14, style = "up"})
  add(pda.repeatbutton, {id = ID_LEFT, x = 10, y = 176, w = 16, h = 14, style = "left"})
  add(pda.repeatbutton, {id = ID_RIGHT, x = 50, y = 176, w = 16, h = 14, style = "right"})
  add(pda.repeatbutton, {id = ID_DOWN, x = 30, y = 190, w = 16, h = 14, style = "down"})
  -- ANCHOR_END: buttons
  add(pda.label, {id = ID_POS, x = 80, y = 176, w = 100, text = string.format("x %d, y %d", st.x, st.y)})
end

-- Text: a heading, boxed, password and number fields, a check list and two columns.
tabs[2] = function()
  add(pda.label, {id = ID_HEAD, x = 8, y = 42, w = 224, text = "Account", style = "heading"})
  add(pda.label, {id = ID_NAME_L, x = 8, y = 64, text = "Name:"})
  add(pda.field, {id = ID_NAME, x = 76, y = 61, w = 156, h = 18, text = st.name, max = 40, style = "boxed"})
  add(pda.label, {id = ID_PASS_L, x = 8, y = 86, text = "Password:"})
  add(pda.field, {id = ID_PASS, x = 76, y = 83, w = 156, h = 18, text = st.pass, max = 30,
                  password = true, style = "boxed"})
  add(pda.label, {id = ID_AGE_L, x = 8, y = 108, text = "Age:"})
  add(pda.field, {id = ID_AGE, x = 76, y = 105, w = 60, text = st.age, max = 4, number = true})
  add(pda.list, {id = ID_SHOP, x = 8, y = 128, w = 100, h = 84, items = SHOPPING, style = "checks"})
  add(pda.list, {id = ID_WEEKS, x = 116, y = 128, w = 116, h = 84, style = "columns",
                 items = {"Monday\t3", "Tuesday\t1", "Wednesday\t-", "Thursday\t7", "Friday\t2"}})
  for i in pairs(st.got) do
    pda.checked(ID_SHOP, i, true)
  end
end

-- Bars: sliders and the three progress bars, all moved together.
tabs[3] = function()
  local v = st.level
  add(pda.slider, {id = ID_VOL, x = 8, y = 44, w = 24, h = 150, min = 0, max = 100, step = 5,
                   value = v, style = "vertical value"})
  add(pda.slider, {id = ID_TICKS, x = 44, y = 44, w = 188, min = 0, max = 100, step = 10,
                   value = v, style = "ticks"})
  add(pda.slider, {id = ID_VALUE, x = 44, y = 70, w = 188, min = 0, max = 100, value = v,
                   style = "value"})
  add(pda.progress, {id = ID_SEG, x = 44, y = 100, w = 188, h = 12, value = v, style = "segment"})
  add(pda.progress, {id = ID_CHOMP, x = 44, y = 122, w = 188, value = v, style = "chomp"})
  add(pda.progress, {id = ID_PLAIN, x = 44, y = 146, w = 188, h = 10, value = v})
  add(pda.label, {id = ID_CHOMP_L, x = 44, y = 164, w = 188, h = 50, style = "wrap",
                  text = "One value drives every bar. Drag a slider to watch the dots go."})
end

-- Dialogs: the revision 8 dialogs, one button each.
tabs[4] = function()
  add(pda.label, {id = ID_ABOUT, x = 8, y = 42, w = 224, h = 34, style = "wrap",
                  text = "Each button opens a dialog. The answer shows on the bar below."})
  add(pda.button, {id = ID_PROMPT, x = 8, y = 78, w = 108, text = "Prompt..."})
  add(pda.button, {id = ID_SECRET, x = 124, y = 78, w = 108, text = "Password..."})
  add(pda.button, {id = ID_NUMBER, x = 8, y = 104, w = 108, text = "Number..."})
  add(pda.button, {id = ID_CHOOSE, x = 124, y = 104, w = 108, text = "Choose..."})
  add(pda.button, {id = ID_WORK, x = 8, y = 130, w = 108, text = "Progress..."})
  add(pda.button, {id = ID_STATUS, x = 124, y = 130, w = 108, text = "Status"})
end

local function open_tab(t)
  for _, id in ipairs(shown) do
    if id == ID_NAME then st.name = pda.get(ID_NAME)
    elseif id == ID_PASS then st.pass = pda.get(ID_PASS)
    elseif id == ID_AGE then st.age = pda.get(ID_AGE)
    end
    pda.remove(id)
  end
  shown = {}
  pda.fill_rect(0, 37, 240, 180, pda.BG)
  tabs[t]()
  pda.draw_controls()
end

function app.start()
  pda.title("Styles")
  pda.tabs{id = ID_TABS, x = 4, y = 18, w = 232, h = 18, items = {"Buttons", "Text", "Bars", "Dialogs"}}
  pda.label{id = ID_SAID, x = 4, y = 218, w = 232, h = 18, text = "Tap a control.", style = "reversed"}
  tabs[1]()
end

local function nudge(dx, dy)
  st.x, st.y = st.x + dx, st.y + dy
  pda.set(ID_POS, string.format("x %d, y %d", st.x, st.y))
end

function app.control(id, value)
  if id == ID_TABS then open_tab(value)
  elseif id == ID_UP then nudge(0, -1)
  elseif id == ID_DOWN then nudge(0, 1)
  elseif id == ID_LEFT then nudge(-1, 0)
  elseif id == ID_RIGHT then nudge(1, 0)
  elseif id == ID_OK or id == ID_SQUARE or id == ID_SMALL or id == ID_SUN then
    said(({[ID_OK] = "OK", [ID_SQUARE] = "Square", [ID_SMALL] = "Small", [ID_SUN] = "Sun"})[id] ..
         " pressed.")
  elseif id == ID_DAY or id == ID_WEEK or id == ID_MONTH then
    st.view = id
    said("Show a " .. ({[ID_DAY] = "day", [ID_WEEK] = "week", [ID_MONTH] = "month"})[id] .. ".")
  elseif id == ID_S or id == ID_M or id == ID_L then
    st.size = id
    said("Size: " .. ({[ID_S] = "small", [ID_M] = "medium", [ID_L] = "large"})[id] .. ".")
  elseif id == ID_WIFI or id == ID_SOUND then
    if id == ID_WIFI then st.wifi = value else st.sound = value end
    said((id == ID_WIFI and "Wi-Fi " or "Sound ") .. (value and "on." or "off."))
  elseif id == ID_SHOP then
    local got = {}
    st.got = {}
    for i, item in ipairs(SHOPPING) do
      if pda.checked(ID_SHOP, i) then
        got[#got + 1] = item
        st.got[i] = true
      end
    end
    said(#got > 0 and "Got: " .. table.concat(got, ", ") or "Nothing yet.")
  elseif id == ID_WEEKS then
    said("Day " .. value .. ".")
  elseif id == ID_VOL or id == ID_TICKS or id == ID_VALUE then
    level(value)
  elseif id == ID_PROMPT then
    local s = pda.prompt("Rename", "Name:", st.name)
    if s then st.name = s end
    said(s and "Name: " .. s or "Cancelled.")
  elseif id == ID_SECRET then
    local s = pda.prompt("Password", "Password:", "", "password")
    said(s and ("A password of " .. #s .. " letters.") or "Cancelled.")
  elseif id == ID_NUMBER then
    local s = pda.prompt("Age", "Years:", st.age, "number", 4)
    if s then st.age = s end
    said(s and "Age: " .. s or "Cancelled.")
  elseif id == ID_CHOOSE then
    local i = pda.choose("Fruit", FRUIT, 3)
    said(i and "Chose " .. FRUIT[i] .. "." or "Cancelled.")
  elseif id == ID_WORK then
    -- A job done a step at a time from the timer; it could also run in one go, calling
    -- pda.progress_set as it goes.
    pda.progress_open("Counting", "Step 0 of 10")
    work = 0
    pda.timer(100)
  elseif id == ID_STATUS then
    pda.status("A status line: gone in 3 seconds.", 3000)
  end
end

-- ANCHOR: progress
function app.timer()
  if not work then return end
  work = work + 1
  if not pda.progress_set(work * 10, "Step " .. work .. " of 10") then
    pda.progress_close()
    said("Cancelled at step " .. work .. ".")
    work = nil
    return
  end
  if work >= 10 then
    pda.progress_close()
    work = nil
    said("Done: 10 steps.")
    return
  end
  pda.timer(100)
end
-- ANCHOR_END: progress

return app
