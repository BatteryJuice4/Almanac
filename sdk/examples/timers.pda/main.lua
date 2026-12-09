-- Timers: the controls of pda.h revision 26. A week strip whose marked days had a
-- finished session, a duration selector and the duration picker, a countdown in big
-- digits that runs by itself, and a stopwatch (a countdown counting up). An SDK example.

local app = {}

local ID_WEEK, ID_LEN_L, ID_LEN, ID_TIME, ID_GO, ID_RESET, ID_CHOOSE = 1, 2, 3, 4, 5, 6, 7
local ID_SPENT_L, ID_SPENT, ID_SAID = 8, 9, 10

local MONTHS = {"January", "February", "March", "April", "May", "June", "July", "August",
                "September", "October", "November", "December"}
local st = {len = 25 * 60, done = {}} -- done["2026-12-09"] = true: a session finished

local function said(text)
  pda.set(ID_SAID, text)
end

local function key(d)
  return string.format("%04d-%02d-%02d", d.year, d.month, d.day)
end

-- ANCHOR: marks
-- Days since 1970-01-01 and back (proleptic Gregorian), for the week's dates.
local function days(y, m, d)
  y = m <= 2 and y - 1 or y
  local era = y // 400
  local yoe = y - era * 400
  local doy = (153 * (m + (m > 2 and -3 or 9)) + 2) // 5 + d - 1
  return era * 146097 + yoe * 365 + yoe // 4 - yoe // 100 + doy - 719468
end

local function civil(z)
  z = z + 719468
  local era = z // 146097
  local doe = z - era * 146097
  local yoe = (doe - doe // 1460 + doe // 36524 - doe // 146096) // 365
  local doy = doe - (365 * yoe + yoe // 4 - yoe // 100)
  local mp = (5 * doy + 2) // 153
  local m = mp < 10 and mp + 3 or mp - 9
  return {year = yoe + era * 400 + (m <= 2 and 1 or 0), month = m,
          day = doy - (153 * mp + 2) // 5 + 1}
end

-- Marks the days of the week shown that had a finished session (0 = Sunday).
local function mark_week()
  local d = pda.get(ID_WEEK)
  local n = days(d.year, d.month, d.day)
  local sunday = n - (n + 4) % 7 -- 1970-01-01 was a Thursday
  for i = 0, 6 do
    pda.checked(ID_WEEK, i + 1, st.done[key(civil(sunday + i))] == true)
  end
end
-- ANCHOR_END: marks

local function go_text()
  pda.set(ID_GO, pda.running(ID_TIME) and "Pause" or "Start")
end

function app.start()
  pda.title("Timers")
  -- ANCHOR: week
  pda.month{id = ID_WEEK, x = 4, y = 18, w = 232, h = 46, style = "week",
            year = 2026, month = 12, day = 9}
  -- ANCHOR_END: week
  st.done["2026-12-07"], st.done["2026-12-08"] = true, true
  mark_week()

  -- ANCHOR: countdown
  pda.label{id = ID_LEN_L, x = 8, y = 73, text = "Work for:", font = "bold"}
  pda.duration{id = ID_LEN, x = 84, y = 70, w = 100, secs = st.len}
  pda.countdown{id = ID_TIME, x = 4, y = 92, w = 232, h = 48, secs = st.len,
                style = "digits", align = "center"}
  pda.button{id = ID_GO, x = 30, y = 148, w = 56, text = "Start"}
  pda.button{id = ID_RESET, x = 92, y = 148, w = 56, text = "Reset"}
  pda.button{id = ID_CHOOSE, x = 154, y = 148, w = 56, text = "Choose..."}
  pda.label{id = ID_SPENT_L, x = 8, y = 180, text = "This session:"}
  pda.countdown{id = ID_SPENT, x = 120, y = 180, w = 112, style = "up", align = "right"}
  -- ANCHOR_END: countdown
  pda.label{id = ID_SAID, x = 4, y = 222, w = 232, text = "", font = "small"}
  pda.draw_controls()
end

local function reset(secs)
  st.len = secs
  pda.run(ID_TIME, false)
  pda.run(ID_SPENT, false)
  pda.set(ID_TIME, secs)
  pda.set(ID_SPENT, 0)
  go_text()
  pda.draw_controls()
end

function app.control(id, value)
  if id == ID_LEN then -- the length chosen in its picker, in seconds
    reset(value)
    said(string.format("Sessions of %d min.", value // 60))
  elseif id == ID_GO then
    local on = not pda.running(ID_TIME)
    pda.run(ID_TIME, on)
    pda.run(ID_SPENT, on)
    go_text()
    said(on and "Working." or "Paused.")
  elseif id == ID_RESET then
    reset(st.len)
    said("")
  elseif id == ID_CHOOSE then
    -- ANCHOR: prompt
    local secs = pda.prompt_duration("Session Length", st.len, true)
    if secs then
      pda.set(ID_LEN, secs)
      reset(secs)
    end
    -- ANCHOR_END: prompt
  elseif id == ID_TIME and value == 0 then
    pda.run(ID_SPENT, false)
    go_text()
    st.done[key(pda.get(ID_WEEK))] = true -- the day chosen in the strip
    mark_week()
    pda.draw_controls()
    said("Time's up: a session done.")
  elseif id == ID_WEEK then
    mark_week()
    pda.draw_controls()
    local d = pda.get(ID_WEEK)
    said(string.format("%d %s.", d.day, MONTHS[d.month]))
  end
end

return app
