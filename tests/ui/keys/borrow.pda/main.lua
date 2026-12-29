-- Borrow (tests/ui/borrow.txt): borrows the front buttons, and a phone's soft and number keys
-- (pda.h revision 73), and shows the last key pressed and let go. Give Back returns them.
local ID_BACK, ID_LAST, ID_LENT = 1, 2, 3
local app = {}
local log = {}

local function note(s)
  log[#log + 1] = s
  pda.write("log.txt", table.concat(log, "\n"))
  pda.set(ID_LAST, s)
end

function app.start()
  pda.title("Borrow")
  local lent = pda.borrow_keys("app", "soft", "numbers")
  pda.label{id = ID_LENT, x = 8, y = 26, w = 224, text = "Lent: " .. table.concat(lent, " ")}
  pda.label{id = ID_LAST, x = 8, y = 60, w = 224, text = "Press a button", font = "large"}
  pda.button{id = ID_BACK, x = 8, y = 200, w = 90, text = "Give Back"}
end

function app.key(name)
  local held = {}
  for k in pairs(pda.keys_held()) do held[#held + 1] = k end
  table.sort(held)
  note("down " .. name .. " held " .. table.concat(held, ","))
end

function app.key_up(name)
  note("up " .. name)
end

function app.control(id)
  if id == ID_BACK then
    pda.borrow_keys()
    pda.set(ID_LENT, "Lent: none")
  end
end

return app
