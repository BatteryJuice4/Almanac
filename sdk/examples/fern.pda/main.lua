-- Fern: when to water a plant, with a glance card (pda.h revision 51). The card says when it
-- needs water next; the launcher and Today show it only if the user turned glance cards on in
-- Settings (they are off at first). Below, the cards of every app, as Today would list them.
local app = {}

local WATERED, EVERY, NEXT, LAST, CARDS = 1, 2, 3, 4, 5
local DAYS = {2, 3, 5, 7}
local ITEMS = {"Every 2 days", "Every 3 days", "Every 5 days", "Every 7 days"}
local DAY = 86400

local last, every = nil, 2 -- when it was watered, and DAYS[every]

local function load()
  local s = pda.read("fern.txt")
  if s then
    local t, e = s:match("^(%d+) (%d+)")
    last, every = tonumber(t), tonumber(e) or 2
  end
end

local function save()
  pda.write("fern.txt", string.format("%d %d\n", last or 0, every))
end

-- Whole days from today to the day of t (local time).
local function days_until(t)
  return (t // DAY) - (pda.now() // DAY)
end

-- ANCHOR: glance
local function update()
  local text
  if not last then
    pda.set(NEXT, "Not watered yet.")
    pda.set(LAST, "")
    text = "Water it, then tap Watered"
  else
    local due = last + DAYS[every] * DAY
    local d = days_until(due)
    local when = d <= 0 and "Water it today!" or d == 1 and "Water it tomorrow"
                 or ("Water it in " .. d .. " days")
    pda.set(NEXT, when)
    pda.set(LAST, "Last watered " .. pda.format("day", last))
    text = when .. "\nWatered " .. pda.format("day", last)
  end
  pda.glance(text) -- the card; setting the same text again changes nothing
end
-- ANCHOR_END: glance

local function list_cards()
  local cards, why = pda.glances()
  if not cards then
    pda.set(CARDS, "Glance cards are off in Settings.")
  else
    local names = {}
    for i, c in ipairs(cards) do names[i] = c.name end
    pda.set(CARDS, #cards .. " card(s): " .. table.concat(names, ", "))
  end
end

function app.start()
  pda.title("Fern")
  load()
  pda.label{id = NEXT, x = 8, y = 26, w = 224, font = "large", text = ""}
  pda.label{id = LAST, x = 8, y = 54, w = 224, text = ""}
  pda.button{id = WATERED, x = 8, y = 80, text = "Watered Today"}
  pda.popup{id = EVERY, x = 120, y = 82, w = 112, items = ITEMS, sel = every}
  pda.label{id = CARDS, x = 8, y = 216, w = 224, text = ""}
  update()
  list_cards()
end

function app.control(id, value)
  if id == WATERED then
    last = pda.now()
  elseif id == EVERY then
    every = value
  else
    return
  end
  save()
  update()
  list_cards()
end

return app
