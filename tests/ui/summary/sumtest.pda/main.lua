-- Sum Test (tests/ui/summary.txt): shows what pda.h revision 20's summaries return.
local app = {}

local function hm(t)
  local d = pda.date(t)
  return string.format("%d/%d %02d:%02d", d.month, d.day, d.hour, d.min)
end

local function md(t)
  local d = pda.date(t)
  return string.format("%d/%d", d.month, d.day)
end

local function report()
  local out = {}
  local function add(s) out[#out + 1] = s end
  add("Agenda, 2 days:")
  for _, e in ipairs(pda.agenda(2)) do
    add(string.format(" %s %s%s %s", hm(e.start),
        e.all_day and "all day" or (e.minutes .. "m"), e.alarm and " (a)" or "", e.title))
  end
  add("To do:")
  for _, t in ipairs(pda.todos()) do
    add(string.format(" p%d %s %s", t.priority, t.due and md(t.due) or "-", t.text))
  end
  local u = pda.unread()
  add(string.format("Unread: mail %d, texts %d, mesh %d, notes %d", u.mail, u.texts,
      u.mesh, u.notifications))
  local f = pda.forecast()
  if f then
    add(string.format("Weather: %s %.1f %s, %d days, %s", f.place, f.temp, f.cond, #f.days,
        f.fahrenheit and "F" or "C"))
    local d1 = f.days[1]
    add(string.format(" %s hi %.1f lo %.1f %s", md(d1.date), d1.hi, d1.lo, d1.cond))
    add(string.format(" alerts %d: %s (%d)", f.alerts, f.alert or "", f.severity or 0))
  else
    add("Weather: none")
  end
  local h = pda.home()
  add(h and string.format("Home: %s %.2f %.2f", h.city, h.lat, h.lon) or "Home: none")
  local s = pda.power_source()
  add("Power: " .. (s.usb and "USB" or "battery") .. (s.charging and ", charging" or ""))
  local kinds = {}
  for _, e in ipairs(pda.power_history(8)) do
    kinds[#kinds + 1] = e.kind .. (e.percent and ("@" .. e.percent) or "")
  end
  add("History: " .. table.concat(kinds, " "))
  return table.concat(out, "\n")
end

function app.start()
  pda.title("Sum Test")
  pda.field{id = 1, x = 2, y = 18, w = 236, h = 220, style = "view", font = "small", max = 2000,
            text = report()}
end

return app
