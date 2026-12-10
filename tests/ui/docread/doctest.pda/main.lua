-- Doc Test (tests/ui/docread.txt): pda.h revision 32 from Lua: the card's maps, books and
-- GPS tracks listed and read in parts, the app's own files read in parts, names refused.
-- The first run allows the tracks when asked; once the script has blocked them in the
-- app's Info, the second run is refused. Results on the screen and in result.txt /
-- blocked.txt for the script's filehas.
local app = {}

local function list(kind)
  local l, why = pda.documents(kind)
  if not l then return "(" .. why .. ")" end
  table.sort(l)
  return table.concat(l, " ")
end

local function show(v, why)
  if v == nil then return "nil, " .. tostring(why) end
  return "\"" .. v:gsub("\n", "|") .. "\"" -- a new line as |
end

local function first_run()
  local out = {}
  local function add(s) out[#out + 1] = s end
  add(pda.API_REVISION >= 32 and "revision 32 or later" or "revision " .. pda.API_REVISION)
  add("maps: " .. list("map"))
  add("city size: " .. tostring(pda.document_size("map", "city.map")))
  add("city 11..20: " .. show(pda.read_document("map", "city.map", 11, 10)))
  add("city from 26: " .. show(pda.read_document("map", "city.map", 26)))
  add("city past end: " .. show(pda.read_document("map", "city.map", 1000, 5)))
  add("park whole: " .. show(pda.read_document("map", "park.map")))
  add("no such map: " .. show(pda.read_document("map", "none.map")))
  add("climbing out: " .. show(pda.read_document("map", "../todo.json")))
  add("in a folder: " .. show(pda.read_document("map", "sub/inner.map")))
  add("books: " .. list("book"))
  pda.write("own.txt", "0123456789")
  add("own 3..6: " .. show(pda.read("own.txt", 3, 4)))
  add("own from 8: " .. show(pda.read("own.txt", 8)))
  add("own past end: " .. show(pda.read("own.txt", 50, 4)))
  add("tracks: " .. list("track"))
  add("track start: " .. show(pda.read_document("track", "2026-12-08-walk.gpx", 0, 5)))
  add("bad kind: " .. tostring(pcall(pda.documents, "photo")))
  return table.concat(out, "\n")
end

local function second_run()
  return "tracks: " .. list("track") .. "\ntrack read: " ..
    show(pda.read_document("track", "2026-12-08-walk.gpx", 0, 5)) ..
    "\nmaps still: " .. list("map")
end

function app.start()
  pda.title("Doc Test")
  local second = pda.read("result.txt") ~= nil
  local text = second and second_run() or first_run()
  pda.field{id = 1, x = 2, y = 18, w = 236, h = 220, style = "view", max = 3000, text = text,
            font = "small"}
  pda.write(second and "blocked.txt" or "result.txt", text .. "\n")
end

return app
