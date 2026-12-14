-- When: the same moment in every form pda.format writes, the way the user likes times and
-- dates (Settings > Date and Time, pda.h revision 40), and a week from the user's first day.

local FORMS = {"time", "tight", "hour", "date", "weekday", "long", "day"}
local DAYS = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"}

-- ANCHOR: month
-- Text of your own, such as a full month name: the order says which comes first.
local MONTHS = {"January", "February", "March", "April", "May", "June", "July", "August",
                "September", "October", "November", "December"}

local function month_day(t)
  local d = pda.date(t)
  if pda.time_style().order == "mdy" then
    return MONTHS[d.month] .. " " .. d.day
  end
  return d.day .. " " .. MONTHS[d.month]
end
-- ANCHOR_END: month

local app = {}

-- ANCHOR: week
-- A week as the user's calendars show it. wday and week count from 1 = Sunday.
local function draw_week(x, y, now)
  local today, first = pda.date(now).wday, pda.time_style().week
  for i = 0, 6 do
    local day = (first - 1 + i) % 7 + 1
    local w = pda.text_width(DAYS[day], "bold")
    if day == today then
      pda.round_rect(x + i * 30 - 4, y - 2, w + 8, 18, 4, pda.ACCENT)
    end
    pda.text(x + i * 30, y, DAYS[day], "bold")
  end
end
-- ANCHOR_END: week

function app.start()
  pda.title("When")
  pda.timer(60000)
end

function app.draw()
  local now = pda.now()
  pda.fill_rect(0, 20, 240, 220, pda.BG)
  for i, what in ipairs(FORMS) do
    local y = 10 + i * 18
    pda.text(8, y, what)
    pda.text(80, y, pda.format(what, now), "bold")
  end
  pda.text(8, 166, "in full")
  pda.text(80, 166, month_day(now), "bold")
  draw_week(18, 204, now)
end

function app.timer()
  app.draw()
  pda.timer(60000)
end

return app
