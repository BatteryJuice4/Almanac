-- Rec Test (tests/ui/records.txt): pda.h revision 31's records from Lua. The first run
-- lists, reads, replaces, adds and deletes events, contacts and to-dos; once the script
-- has hidden private records, the second run finds the private event locked. Results go
-- on the screen and into result.txt / locked.txt for the script's filehas; revision 63's
-- expenses into expense.txt only (the screen stays as it was).
local app = {}

local function ids(list)
  local out = {}
  for _, r in ipairs(list) do
    local flags = (r.private and "p" or "") .. (r.locked and "L" or "")
    local id = #r.id == 36 and "new" or r.id -- a random ID: the same picture every run
    out[#out + 1] = id .. (flags ~= "" and ("(" .. flags .. ")") or "")
  end
  return table.concat(out, " ")
end

local function all_summed(list)
  for _, r in ipairs(list) do
    if not r.locked and r.sum == 0 then return false end
  end
  return true
end

local function sum_of(list, id)
  for _, r in ipairs(list) do
    if r.id == id then return r.sum end
  end
end

local function first_run()
  local out = {}
  local function add(s) out[#out + 1] = s end
  add(pda.API_REVISION >= 31 and "revision 31 or later" or "revision " .. pda.API_REVISION)

  -- events
  local ev = assert(pda.records("event"))
  add("events: " .. ids(ev))
  add("summed: " .. tostring(all_summed(ev)))
  local a1 = pda.record("event", "a1")
  add("a1 keeps ATTENDEE: " .. tostring(a1:find("ATTENDEE", 1, true) ~= nil))
  add("b2 has its moved date: " .. tostring(pda.record("event", "b2"):find("RECURRENCE-ID", 1, true) ~= nil))
  add("put a1: " .. tostring(pda.put_record("event", (a1:gsub("SUMMARY:Dentist", "SUMMARY:Dentist moved")))))
  local again = pda.record("event", "a1")
  add("a1 now: " .. tostring(again:find("Dentist moved", 1, true) ~= nil) ..
      ", ATTENDEE " .. tostring(again:find("ATTENDEE", 1, true) ~= nil))
  local ev2 = pda.records("event")
  add("a1's sum changed: " .. tostring(sum_of(ev, "a1") ~= sum_of(ev2, "a1")))
  local new = pda.put_record("event", "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\n" ..
    "DTSTART:20261210T150000\r\nDTEND:20261210T160000\r\nSUMMARY:Tea with Ana\r\n" ..
    "END:VEVENT\r\nEND:VCALENDAR\r\n")
  add("new event id: " .. tostring(new and #new))
  add("delete b2: " .. tostring(pda.delete_record("event", "b2")))
  add("b2 again: " .. tostring(select(2, pda.record("event", "b2"))))
  add("delete b2 again: " .. tostring(select(2, pda.delete_record("event", "b2"))))
  add("not an event: " .. tostring(select(2, pda.put_record("event", "hello"))))
  add("events: " .. #pda.records("event"))

  -- contacts
  add("contacts: " .. ids(assert(pda.records("contact"))))
  add("ann keeps X-PET: " .. tostring(pda.record("contact", "u-ann"):find("X-PET", 1, true) ~= nil))
  local cy = pda.put_record("contact", "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Young;Cy;;;\r\n" ..
    "FN:Cy Young\r\nTEL;TYPE=CELL:555-0199\r\nEND:VCARD\r\n")
  add("new contact id: " .. tostring(cy and #cy))
  add("delete bob: " .. tostring(pda.delete_record("contact", "u-bob")))
  add("two cards: " .. tostring(select(2, pda.put_record("contact",
    "BEGIN:VCARD\r\nFN:A\r\nEND:VCARD\r\nBEGIN:VCARD\r\nFN:B\r\nEND:VCARD\r\n"))))
  add("contacts: " .. #pda.records("contact"))

  -- to-dos
  add("todos: " .. ids(assert(pda.records("todo"))))
  local t1 = pda.record("todo", "t1")
  add("put t1: " .. tostring(pda.put_record("todo", (t1:gsub("Buy stamps", "Buy stamps and envelopes")))))
  local t3 = pda.put_record("todo", '{"text": "Call the plumber", "priority": 2}')
  add("new todo id: " .. tostring(t3 and #t3))
  add("delete t2: " .. tostring(pda.delete_record("todo", "t2")))
  add("todos: " .. #pda.records("todo"))
  add("bad kind: " .. tostring(pcall(pda.records, "memo")))
  return table.concat(out, "\n")
end

-- revision 63: Expenses' rows
local function expenses()
  local out = {}
  local function add(s) out[#out + 1] = s end
  local list = assert(pda.records("expense"))
  add("expenses: " .. ids(list))
  local a1 = pda.record("expense", "00000000000000a1")
  add("a1: " .. tostring(a1))
  add("put a1: " .. tostring(pda.put_record("expense", (a1:gsub("42.10", "44.60")))))
  add("a1 now: " .. tostring(pda.record("expense", "00000000000000A1")))
  local new = pda.put_record("expense", ",2026-12-09,Meals,4.50,Cash,Corner Cafe,Tea")
  add("new expense id: " .. tostring(new and #new))
  add("new row: " .. tostring(new and pda.record("expense", new)))
  local mine = pda.put_record("expense", "00000000000000b7,2026-12-08,Fun,-5.00,Cash,Cinema,Refund")
  add("own id kept: " .. tostring(mine))
  add("delete a2: " .. tostring(pda.delete_record("expense", "00000000000000a2")))
  add("a2 again: " .. tostring(select(2, pda.record("expense", "00000000000000a2"))))
  add("not an expense: " .. tostring(select(2, pda.put_record("expense", "hello"))))
  add("two rows: " .. tostring(select(2, pda.put_record("expense",
    "2026-12-01,Fun,1.00\n2026-12-02,Fun,2.00"))))
  add("expenses: " .. #pda.records("expense"))
  local all = pda.read_records("expense")
  add("read all: " .. #all .. ", first " .. tostring(all[1]))
  add("from 3: " .. #pda.read_records("expense", 3) .. ", todos " .. #pda.read_records("todo"))
  return table.concat(out, "\n")
end

local function second_run()
  local out = {}
  local function add(s) out[#out + 1] = s end
  add("events: " .. ids(assert(pda.records("event"))))
  add("get c3: " .. tostring(select(2, pda.record("event", "c3"))))
  add("delete c3: " .. tostring(select(2, pda.delete_record("event", "c3"))))
  add("put c3: " .. tostring(select(2, pda.put_record("event",
    "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:c3\r\nDTSTART:20261212\r\nSUMMARY:x\r\n" ..
    "END:VEVENT\r\nEND:VCALENDAR\r\n"))))
  return table.concat(out, "\n")
end

function app.start()
  pda.title("Rec Test")
  local second = pda.read("result.txt") ~= nil
  local text = second and second_run() or first_run()
  pda.field{id = 1, x = 2, y = 18, w = 236, h = 220, style = "view", max = 3000, text = text,
            font = "small"}
  pda.write(second and "locked.txt" or "result.txt", text .. "\n")
  if not second then
    pda.write("expense.txt", expenses() .. "\n")
  end
end

return app
