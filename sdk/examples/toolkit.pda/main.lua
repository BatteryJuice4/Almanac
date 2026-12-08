-- Toolkit: the controls and styles of pda.h revision 10, one tab of them at a time.
-- An SDK example: star ratings, a combo field, an ink pad with a signature line, a hold
-- button, a gauge, page dots, colour swatches, a toolbar, an icon grid and an outline.

local app = {}

local ID_TABS, ID_SAID = 1, 2
-- Input tab
local ID_RATE_L, ID_RATE, ID_FRUIT_L, ID_FRUIT, ID_SIGN, ID_SAVE, ID_ERASE = 10, 11, 12, 13, 14, 15, 16
-- Show tab
local ID_GAUGE, ID_SPEED, ID_PREV, ID_DOTS, ID_NEXT, ID_SWATCH, ID_TOOLS = 20, 21, 22, 23, 24, 25, 26
-- Lists tab
local ID_GRID, ID_TREE = 30, 31

local FRUIT = {"Apples", "Pears", "Plums", "Figs", "Quinces"}
local TOOLS = {"plus", "minus", "trash", "star", "gear"}
local COLOURS = {[0] = "black", "blue", "green", "cyan", "red", "magenta", "yellow", "white"}
local APPS = {
  "mail\tMail", "calendar\tDates", "person\tPeople", "note\tMemos", "clock\tClock",
  "gear\tSetup", "star\tFaves", "folder\tFiles", "flag\tTasks", "home\tHome",
}
local TREE = {
  "Garden", "  Vegetables", "    Beans", "    Kale", "  Fruit", "    Apples",
  "Kitchen", "  Shelves", "  Paint",
}

local st = {rate = 3, fruit = "Plums", speed = 60, page = 1, colour = 4, ink = nil}
local shown = {}

local function said(text)
  pda.set(ID_SAID, text)
end

local function add(make, spec)
  make(spec)
  shown[#shown + 1] = spec.id
end

local tabs = {}

-- Input: a star rating, a combo field, an ink pad and a hold button.
tabs[1] = function()
  -- ANCHOR: input
  add(pda.label, {id = ID_RATE_L, x = 8, y = 44, text = "Rating:"})
  add(pda.slider, {id = ID_RATE, x = 70, y = 41, w = 120, h = 18, min = 0, max = 5,
                   value = st.rate, style = "stars"})
  add(pda.label, {id = ID_FRUIT_L, x = 8, y = 68, text = "Fruit:"})
  add(pda.field, {id = ID_FRUIT, x = 70, y = 65, w = 150, h = 18, max = 20, text = st.fruit,
                  items = FRUIT, style = "combo"})
  add(pda.sketch, {id = ID_SIGN, x = 8, y = 90, w = 224, h = 80, style = "sign"})
  add(pda.button, {id = ID_SAVE, x = 8, y = 178, w = 60, h = 22, text = "Save"})
  add(pda.button, {id = ID_ERASE, x = 120, y = 178, w = 112, h = 22, text = "Hold to clear",
                   style = "hold"})
  -- ANCHOR_END: input
  if st.ink then pda.set(ID_SIGN, st.ink) end
end

-- Show: a gauge a slider drives, page dots, swatches and a toolbar.
tabs[2] = function()
  -- ANCHOR: show
  add(pda.progress, {id = ID_GAUGE, x = 8, y = 40, w = 110, h = 72, value = st.speed,
                     style = "gauge"})
  add(pda.slider, {id = ID_SPEED, x = 126, y = 70, w = 106, value = st.speed, step = 5})
  add(pda.repeatbutton, {id = ID_PREV, x = 70, y = 118, w = 16, h = 14, style = "left"})
  add(pda.progress, {id = ID_DOTS, x = 90, y = 120, w = 60, h = 10, min = 1, max = 5,
                     value = st.page, style = "dots"})
  add(pda.repeatbutton, {id = ID_NEXT, x = 154, y = 118, w = 16, h = 14, style = "right"})
  add(pda.swatch, {id = ID_SWATCH, x = 8, y = 142, w = 224, h = 26, value = st.colour})
  add(pda.toolbar, {id = ID_TOOLS, x = 8, y = 176, w = 224, h = 24, items = TOOLS})
  -- ANCHOR_END: show
end

-- Lists: an icon grid and an outline that folds.
tabs[3] = function()
  -- ANCHOR: lists
  add(pda.list, {id = ID_GRID, x = 4, y = 40, w = 232, h = 98, items = APPS, style = "grid"})
  add(pda.list, {id = ID_TREE, x = 4, y = 142, w = 232, h = 74, items = TREE, style = "outline"})
  -- ANCHOR_END: lists
end

local function open_tab(t)
  for _, id in ipairs(shown) do
    if id == ID_FRUIT then st.fruit = pda.get(ID_FRUIT) end
    if id == ID_SIGN then st.ink = pda.bits(ID_SIGN) end
    pda.remove(id)
  end
  shown = {}
  pda.fill_rect(0, 37, 240, 180, pda.BG)
  tabs[t]()
  pda.draw_controls()
end

function app.start()
  pda.title("Toolkit")
  pda.tabs{id = ID_TABS, x = 4, y = 18, w = 232, h = 18, items = {"Input", "Show", "Lists"}}
  pda.label{id = ID_SAID, x = 4, y = 218, w = 232, h = 18, text = "Tap a control.", style = "reversed"}
  tabs[1]()
end

local function page(d)
  st.page = math.max(1, math.min(5, st.page + d))
  pda.set(ID_DOTS, st.page)
  said("Page " .. st.page .. " of 5.")
end

function app.control(id, value)
  if id == ID_TABS then open_tab(value)
  elseif id == ID_RATE then
    st.rate = value
    said(value == 0 and "No stars." or ("Rated " .. value .. " of 5."))
  elseif id == ID_FRUIT then said("Fruit: " .. pda.get(ID_FRUIT))
  elseif id == ID_SIGN then said("Signed.")
  elseif id == ID_SAVE then
    -- ANCHOR: save
    local bits, w, h = pda.bits(ID_SIGN)
    said(pda.save_png("signature.png", w, h, bits) and "Saved signature.png." or "Not saved.")
    -- ANCHOR_END: save
  elseif id == ID_ERASE then
    pda.set(ID_SIGN, nil)
    st.ink = nil
    said("Cleared.")
  elseif id == ID_SPEED then
    st.speed = value
    pda.set(ID_GAUGE, value)
  elseif id == ID_PREV then page(-1)
  elseif id == ID_NEXT then page(1)
  elseif id == ID_SWATCH then
    st.colour = value
    said("Colour " .. value .. ": " .. COLOURS[value] .. ".")
  elseif id == ID_TOOLS then said("Tool: " .. TOOLS[value] .. ".")
  elseif id == ID_GRID then said("Open " .. APPS[value]:match("\t(.*)") .. ".")
  elseif id == ID_TREE then said("Chose " .. TREE[value]:match("^%s*(.-)$") .. ".")
  end
end

return app
