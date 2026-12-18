-- Party Plan: step-by-step pages (pda.h revision 58). Four steps with Back and Next; Next waits
-- until the party has a name, and Done on the last step shows what was planned.
local app = {}

local STEPS, NAME, DAY, SAID = 1, 2, 3, 4
local GUESTS = {"Ada", "Ben", "Cy", "Dee"}
local FIRST_GUEST = 10 -- check boxes 10..13

local function summary()
  local who = {}
  for i, name in ipairs(GUESTS) do
    if pda.get(FIRST_GUEST + i - 1) then
      who[#who + 1] = name
    end
  end
  local d = pda.get(DAY)
  return pda.get(NAME) .. " on " .. d.month .. "/" .. d.day .. " with " ..
         (#who > 0 and table.concat(who, ", ") or "nobody yet") .. "."
end

function app.start()
  pda.title("Party Plan")
  -- ANCHOR: steps
  pda.steps{id = STEPS, titles = {"Name the party", "Pick a day", "Who is coming", "All set"}}
  local x, y, w = pda.steps_body(STEPS)
  pda.label{id = 20, x = x + 4, y = y + 8, text = "What is it called?", steps = STEPS, step = 1}
  pda.field{id = NAME, x = x + 4, y = y + 28, w = w - 8, steps = STEPS, step = 1}
  pda.steps_ready(STEPS, 1, false) -- Next waits for a name
  -- ANCHOR_END: steps
  pda.label{id = 21, x = x + 4, y = y + 8, text = "Which day?", steps = STEPS, step = 2}
  pda.datepicker{id = DAY, x = x + 4, y = y + 28, w = 90, year = 2026, month = 12, day = 31,
                 steps = STEPS, step = 2}
  for i, name in ipairs(GUESTS) do
    pda.checkbox{id = FIRST_GUEST + i - 1, x = x + 4, y = y + 6 + (i - 1) * 22, text = name,
                 steps = STEPS, step = 3}
  end
  pda.label{id = SAID, x = x + 4, y = y + 8, w = w - 8, h = 60, style = "wrap", text = "",
            steps = STEPS, step = 4}
end

-- ANCHOR: control
function app.control(id, value, what)
  if id == NAME then -- the name's text: Next waits until there is one
    pda.steps_ready(STEPS, 1, value ~= "")
  elseif id == STEPS then
    if value == 4 and what == "next" then
      pda.set(SAID, "Ready? " .. summary())
    elseif what == "done" then
      pda.set(SAID, "Planned: " .. summary())
    end
  end
end
-- ANCHOR_END: control

return app
