-- Day Plan: a day's timeline (pda.h revision 56). Items are blocks at their times, side by
-- side where they overlap. Tap an empty time to add an item there, tap an item to choose it,
-- drag an item to another time or its bottom edge to another end (Lunch is fixed). Dragging an
-- empty part scrolls the day.
local app = {}

local DAY, DELETE, SAID = 1, 2, 3

local function at(minutes) -- "9:30 am" or "09:30", the user's way
  return pda.format("time", minutes * 60)
end

function app.start()
  pda.title("Day Plan")
  -- ANCHOR: timeline
  pda.timeline{id = DAY, x = 0, y = 16, w = 240, h = 176, first = 7, last = 21, step = 15,
               now = true, move = true, scroll = "8:30",
               items = {{from = "9:00", to = "9:15", title = "Standup"},
                        {from = "9:30", to = "11:00", title = "Write report", mark = true},
                        {from = "10:00", to = "10:30", title = "Call Sam"},
                        {from = "12:00", to = "13:00", title = "Lunch", fixed = true}}}
  -- ANCHOR_END: timeline
  pda.button{id = DELETE, x = 4, y = 198, text = "Delete"}
  pda.label{id = SAID, x = 4, y = 222, w = 232, text = "Tap a time to add an item."}
end

-- ANCHOR: control
function app.control(id, item, minute, what)
  if id == DAY then
    if what == "tap" then
      local n = pda.timeline_count(DAY)
      if n < 64 then
        local to = math.min(minute + 60, 21 * 60)
        local i = pda.timeline_add(DAY, minute, to, "New item " .. n + 1)
        pda.timeline_choose(DAY, i)
        pda.set(SAID, "Added at " .. at(minute) .. ".")
      end
    else
      local from, to, title = pda.timeline_item(DAY, item)
      if what == "move" then
        pda.set(SAID, title .. " moved to " .. at(from) .. ".")
      elseif what == "resize" then
        pda.set(SAID, title .. " now ends at " .. at(to) .. ".")
      else -- "choose"
        pda.set(SAID, title .. ", " .. at(from) .. " to " .. at(to))
      end
    end
  elseif id == DELETE then
    local i = pda.timeline_choose(DAY)
    if i then
      local _, _, title = pda.timeline_item(DAY, i)
      pda.timeline_remove(DAY, i)
      pda.set(SAID, title .. " deleted.")
    else
      pda.set(SAID, "Choose an item first.")
    end
  end
end
-- ANCHOR_END: control

return app
