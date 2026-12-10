-- Asker (tests/ui/promptid.txt): its controls have the ids the OS's prompt dialog uses
-- for its own (1 the field, 2 OK, 3 Cancel). Text typed quickly leaves "field changed"
-- news queued behind the Return that closes the dialog; none of it may reach the app as
-- news of its own controls (the OS once read label 1 as a field and crashed). Each event
-- the app gets is written to events.txt, with how many there were.
local app = {}
local seen = {}

local function note(s)
  seen[#seen + 1] = s
  -- rewritten whole with a count, so a stray event after the last one shows
  pda.write("events.txt", table.concat(seen, "\n") .. "\ncount " .. #seen .. "\n")
end

function app.start()
  pda.title("Asker")
  pda.label{id = 1, x = 8, y = 30, w = 224, text = "Nothing asked yet"}
  pda.button{id = 2, x = 8, y = 60, w = 80, text = "Ask"}
  pda.field{id = 3, x = 8, y = 90, w = 224, text = ""}
end

function app.control(id, value)
  note("control " .. id .. " " .. tostring(value))
  if id == 2 then
    local name = pda.prompt("Ask", "Name:")
    pda.set(1, "Hello, " .. tostring(name))
    note("asked " .. tostring(name))
  end
end

return app
