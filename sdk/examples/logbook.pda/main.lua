-- Logbook: one line for each thing that happened, newest first, kept in log.txt. The
-- manifest's "find": ["log.txt", "*.md"] lets the Find button look in it; a line tapped
-- there opens Logbook at that line (pda.h revision 41).

local ID_LIST, ID_NEW, ID_TEXT = 1, 2, 3
local lines = {}

local app = {}

local function fill(sel)
  pda.set(ID_LIST, "items", lines)
  if sel then pda.set(ID_LIST, sel) end
end

-- ANCHOR: find
-- The number of the line at a place in the text: one more than the line ends before it.
local function line_at(text, pos)
  local _, n = text:sub(1, pos - 1):gsub("\n", "")
  return n + 1
end

function app.start()
  local text = pda.read("log.txt") or ""
  for line in text:gmatch("[^\n]+") do lines[#lines + 1] = line end
  pda.title("Logbook")
  pda.list{id = ID_LIST, x = 4, y = 20, w = 232, h = 176, items = lines}
  pda.field{id = ID_TEXT, x = 4, y = 202, w = 180, hint = "What happened?"}
  pda.button{id = ID_NEW, x = 190, y = 202, w = 46, text = "Add"}
  local file, pos, word = pda.find_target()
  if file == "log.txt" then
    pda.set(ID_LIST, line_at(text, pos))
  elseif file then
    pda.alert("Logbook", '"' .. word .. '" is in ' .. file .. ".")
  end
end
-- ANCHOR_END: find

function app.control(id)
  if id == ID_NEW then
    local t = pda.get(ID_TEXT)
    if t == "" then return end
    table.insert(lines, 1, pda.format("day") .. ": " .. t)
    pda.write("log.txt", table.concat(lines, "\n") .. "\n")
    pda.set(ID_TEXT, "")
    fill(1)
  end
end

return app
