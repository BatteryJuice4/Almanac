-- Book Club: field checks (pda.h revision 60). Each field says what it needs; a field is checked
-- when the cursor leaves it and again as it is mended. Join checks them all, then the club's own
-- rule (a code already taken) with pda.problem.
local app = {}

local NAME, AGE, EMAIL, CODE, JOIN, SAID = 1, 2, 3, 4, 5, 6
local TAKEN = {["BOOK"] = true, ["READ"] = true}

function app.start()
  pda.title("Book Club")
  local labels = {"Name", "Age", "Email", "Code"}
  for i, text in ipairs(labels) do
    pda.label{id = 10 + i, x = 4, y = 24 + (i - 1) * 34, text = text}
  end
  -- ANCHOR: checks
  -- each field leaves room under it for its message (the small font's height + 1)
  pda.field{id = NAME, x = 52, y = 24, w = 184, check = {required = true, length = {2, 30}}}
  pda.field{id = AGE, x = 52, y = 58, w = 50, number = true, check = {number = {12, 120}}}
  pda.field{id = EMAIL, x = 52, y = 92, w = 184, check = {required = true, email = true}}
  pda.field{id = CODE, x = 52, y = 126, w = 90, check = {length = {4, 8}},
            hint = "4 to 8 letters"}
  -- ANCHOR_END: checks
  pda.button{id = JOIN, x = 4, y = 166, w = 50, text = "Join"}
  pda.label{id = SAID, x = 4, y = 192, w = 232, text = ""}
  pda.focus(NAME)
end

-- ANCHOR: join
function app.control(id)
  if id == CODE then
    pda.problem(CODE, nil) -- typing again: the club's own message goes until the next Join
  elseif id == JOIN then
    local n = pda.check_form()
    if n == 0 and TAKEN[pda.get(CODE):upper()] then
      pda.problem(CODE, "That code is taken")
      n = 1
    end
    pda.set(SAID, n == 0 and ("Welcome, " .. pda.get(NAME) .. "!") or
                  (n == 1 and "1 thing to fix." or n .. " things to fix."))
  end
end
-- ANCHOR_END: join

return app
