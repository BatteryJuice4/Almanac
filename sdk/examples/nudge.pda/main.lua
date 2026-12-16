-- Nudge: a reminder that rings even when the app is closed, and work done in the background
-- while the device is off (pda.h revision 44): pda.remind, the reminder() callback,
-- pda.background and pda.launch_reason.
local app = {}

local MINUTES, TEXT, SET, BACKGROUND, STATUS, RUNS = 1, 2, 3, 4, 5, 6

local function runs()
  return tonumber(pda.read("runs.txt") or "") or 0
end

local function show()
  local at = pda.reminder(0)
  pda.set(STATUS, at and ("Rings at " .. pda.format("time", at) .. ".") or "No reminder set.")
  pda.set(RUNS, "Background runs so far: " .. runs())
end

-- ANCHOR: background
-- A background run: the screen stays dark and no dialog opens. Do the work, then exit.
local function work_in_background()
  local n = runs() + 1
  pda.write("runs.txt", tostring(n))
  if n % 4 == 0 then
    pda.notify("Nudge", "Ran " .. n .. " times while the Almanac was off.")
  end
  pda.exit()
end
-- ANCHOR_END: background

function app.start()
  if pda.launch_reason() == "background" then
    return work_in_background()
  end
  pda.title("Nudge")
  pda.label {id = 10, x = 8, y = 28, text = "In"}
  pda.field {id = MINUTES, x = 30, y = 28, w = 30, text = "10", max = 4, number = true}
  pda.label {id = 11, x = 66, y = 28, text = "minutes:"}
  pda.field {id = TEXT, x = 8, y = 50, w = 224, text = "Take the bread out", max = 39}
  pda.button {id = SET, x = 8, y = 74, w = 90, text = "Remind Me"}
  pda.label {id = STATUS, x = 8, y = 100, w = 224, text = ""}
  pda.checkbox {id = BACKGROUND, x = 8, y = 140, text = "Run every 15 minutes while off",
                on = pda.read("every.txt") == "on"}
  pda.label {id = RUNS, x = 8, y = 160, w = 224, text = ""}
  show()
end

-- ANCHOR: remind
function app.control(id, value)
  if id == SET then
    local mins = tonumber(pda.get(MINUTES)) or 10
    local ok, why = pda.remind(0, pda.now() + mins * 60, pda.get(TEXT))
    if not ok then
      pda.alert("Nudge", "No reminder: " .. why .. ".")
    end
    show()
  elseif id == BACKGROUND then
    local ok, why = pda.background(value and 15 or 0)
    if not ok then
      pda.alert("Nudge", "Can't run in the background: " .. why .. ".")
      pda.set(BACKGROUND, false)
      value = false
    end
    pda.write("every.txt", value and "on" or "off")
  end
end

-- It rang (while open, or before this start): the slot is free again.
function app.reminder(slot)
  pda.set(STATUS, "The reminder rang.")
end
-- ANCHOR_END: remind

return app
