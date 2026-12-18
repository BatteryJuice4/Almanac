-- Campsite: folding sections (pda.h revision 59) in a scroll pane. Each heading opens and closes
-- the controls under it, and the sections below move up; Gear's and Food's headings count what
-- is packed, so a closed section still says how far along it is.
local app = {}

local PANE, WHERE, GEAR, FOOD, NOTES = 1, 10, 20, 30, 40
local SITE, DAY, NOTE = 11, 12, 41
local GEAR_ITEMS = {"Tent", "Sleeping bag", "Stove", "Lamp", "Water filter"}
local FOOD_ITEMS = {"Oats", "Rice", "Tea"}

local function count(section, items)
  local n = 0
  for i = 1, #items do
    if pda.get(section + i) then
      n = n + 1
    end
  end
  pda.section_note(section, n .. " of " .. #items)
end

function app.start()
  pda.title("Campsite")
  local S = pda.screen()
  local W, H = S.width, S.height
  pda.pane{id = PANE, x = 0, y = 18, w = W, h = H - 18}
  local hh = pda.section_head_height()
  local w = W - 12 -- room for the pane's scroll bar
  -- ANCHOR: sections
  -- laid out as if all were open: each section's h is its heading plus its body
  local y = 0
  pda.section{id = WHERE, pane = PANE, x = 0, y = y, w = w, h = hh + 48, title = "Where"}
  pda.label{id = 13, pane = PANE, x = 4, y = y + hh + 4, text = "Site", section = WHERE}
  pda.field{id = SITE, pane = PANE, x = 40, y = y + hh + 4, w = w - 44, section = WHERE}
  pda.datepicker{id = DAY, pane = PANE, x = 40, y = y + hh + 26, w = 90, year = 2027,
                 month = 6, day = 12, section = WHERE}
  y = y + hh + 48
  pda.section{id = GEAR, pane = PANE, x = 0, y = y, w = w, h = hh + 4 + 20 * #GEAR_ITEMS,
              title = "Gear"}
  for i, name in ipairs(GEAR_ITEMS) do
    pda.checkbox{id = GEAR + i, pane = PANE, x = 4, y = y + hh + 2 + (i - 1) * 20, text = name,
                 section = GEAR}
  end
  -- ANCHOR_END: sections
  y = y + hh + 4 + 20 * #GEAR_ITEMS
  pda.section{id = FOOD, pane = PANE, x = 0, y = y, w = w, h = hh + 4 + 20 * #FOOD_ITEMS,
              title = "Food", open = false}
  for i, name in ipairs(FOOD_ITEMS) do
    pda.checkbox{id = FOOD + i, pane = PANE, x = 4, y = y + hh + 2 + (i - 1) * 20, text = name,
                 section = FOOD}
  end
  y = y + hh + 4 + 20 * #FOOD_ITEMS
  pda.section{id = NOTES, pane = PANE, x = 0, y = y, w = w, h = hh + 70, title = "Notes"}
  pda.field{id = NOTE, pane = PANE, x = 4, y = y + hh + 4, w = w - 8, h = 60, multiline = true,
            section = NOTES}
  count(GEAR, GEAR_ITEMS)
  count(FOOD, FOOD_ITEMS)
end

-- ANCHOR: control
function app.control(id, value) -- value: a section's true (opened) or false (closed)
  if id > GEAR and id <= GEAR + #GEAR_ITEMS then
    count(GEAR, GEAR_ITEMS)
  elseif id > FOOD and id <= FOOD + #FOOD_ITEMS then
    count(FOOD, FOOD_ITEMS)
  end
end
-- ANCHOR_END: control

return app
