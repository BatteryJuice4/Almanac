-- Getaway: date ranges (pda.h revision 62). A cabin's stay chosen with a date range selector (at
-- most 14 days); the nights and the price worked out with pda.days_between; "Week later" moves the
-- stay with pda.date_add.
local app = {}

local STAY, NIGHTS, LATER = 1, 2, 3
local PER_NIGHT = 85

local function show()
  local first, last = pda.date_range(STAY)
  local nights = pda.days_between(first, last)
  pda.set(NIGHTS, nights == 0 and "A day visit: no night"
                  or string.format("%d nights, %d days: $%d", nights, nights + 1,
                                   nights * PER_NIGHT))
end

function app.start()
  pda.title("Getaway")
  pda.label{id = 10, x = 4, y = 26, text = "Lake cabin, $" .. PER_NIGHT .. " a night"}
  pda.label{id = 11, x = 4, y = 52, text = "Stay"}
  -- ANCHOR: range
  pda.daterange{id = STAY, x = 44, y = 50, w = 150, first = 20270612, last = 20270615, max = 14}
  -- ANCHOR_END: range
  pda.label{id = NIGHTS, x = 4, y = 78, w = 232, text = ""}
  pda.button{id = LATER, x = 4, y = 104, text = "Week later"}
  show()
end

-- ANCHOR: control
function app.control(id, first, last)
  if id == STAY then -- a new stay chosen: first and last as YYYYMMDD
    show()
  elseif id == LATER then
    local a, b = pda.date_range(STAY)
    pda.set_date_range(STAY, pda.date_add(a, 7), pda.date_add(b, 7), 14)
    show()
  end
end
-- ANCHOR_END: control

return app
