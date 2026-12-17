-- Oops: logs kept on the card and crash reports (pda.h revision 48): pda.log, and
-- pda.last_crash at the next start, offered to the app's maker by mail (pda.open).
local app = {}

local STEP, CRASH, STATUS, REPORT, SEND = 1, 2, 3, 4, 5
local steps = 0
local report -- the last crash report, if there was one

-- %XX for everything but letters, digits and a few marks, as a link's query wants.
local function encode(s)
  return (s:gsub("[^%w%-%._~]", function(c) return string.format("%%%02X", c:byte()) end))
end

-- ANCHOR: last_crash
function app.start()
  pda.title("Oops")
  pda.button {id = STEP, x = 8, y = 28, text = "Take a Step"}
  pda.button {id = CRASH, x = 110, y = 28, text = "Crash"}
  pda.label {id = STATUS, x = 8, y = 54, w = 224, text = "No steps yet."}
  report = pda.last_crash() -- once: the next start gets nil
  if report then
    local reason = report:match("Reason:\n([^\n]*)") or "?"
    pda.textview {id = REPORT, x = 8, y = 80, w = 224, h = 60,
                  text = "Last time Oops stopped: " .. reason}
    pda.button {id = SEND, x = 8, y = 146, text = "Mail It to the Maker"}
  end
end
-- ANCHOR_END: last_crash

function app.control(id)
  if id == STEP then
    steps = steps + 1
    pda.log("step " .. steps) -- kept in PDA/logs/oops.log
    pda.set(STATUS, "Steps taken: " .. steps)
  elseif id == CRASH then
    local nothing = nil
    pda.log("about to crash")
    return nothing.field -- an error: the system stops the app and writes a report
  elseif id == SEND then
    pda.open("mailto:maker@example.org?subject=Oops%20crash&body=" .. encode(report))
  end
end

return app
