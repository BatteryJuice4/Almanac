-- Long Page: a scroll pane (pda.h revision 11). A settings page taller than the screen
-- scrolls inside the pane; the title, the status line and the Done button stay put.
-- An SDK example: put controls in a pane with `pane = ID` and y down its content.

local app = {}

local ID_PANE, ID_SAID, ID_DONE, ID_TOP = 1, 2, 3, 4

local ROW = 22 -- one row of the page

-- The page: {kind, label, extra}. Built into the pane by start(), top to bottom.
local PAGE = {
  {"heading", "Display"},
  {"check", "Show seconds"},
  {"check", "Large digits", true},
  {"popup", "Theme", {"Paper", "Ink", "Sky"}},
  {"slider", "Contrast"},
  {"heading", "Sounds"},
  {"switch", "Key clicks", true},
  {"switch", "Alarm sound"},
  {"popup", "Volume", {"Off", "Low", "Medium", "High"}},
  {"heading", "Owner"},
  {"field", "Name", "Ada"},
  {"field", "Phone", ""},
  {"heading", "Power"},
  {"popup", "Auto-off", {"1 minute", "2 minutes", "3 minutes"}},
  {"check", "Stay on in cradle"},
  {"heading", "Clock"},
  {"check", "24-hour time", true},
  {"popup", "Week starts", {"Sunday", "Monday"}},
}

local names, choices = {}, {}

local function said(text)
  pda.set(ID_SAID, text)
end

function app.start()
  pda.title("Long Page")
  local S = pda.screen() -- a bigger screen: a taller pane, the buttons still at the bottom
  local W, H = S.width, S.height
  -- ANCHOR: pane
  pda.pane{id = ID_PANE, x = 0, y = 18, w = W, h = H - 64}
  local id, y = 10, 4
  for _, row in ipairs(PAGE) do
    local kind, text, extra = row[1], row[2], row[3]
    if kind == "heading" then
      pda.label{id = id, pane = ID_PANE, x = 4, y = y + 2, w = 220, text = text,
                style = "heading"}
    elseif kind == "check" then
      pda.checkbox{id = id, pane = ID_PANE, x = 8, y = y, text = text, on = extra}
    elseif kind == "switch" then
      pda.checkbox{id = id, pane = ID_PANE, x = 8, y = y, text = text, on = extra,
                   style = "switch"}
    elseif kind == "popup" then
      pda.label{id = id, pane = ID_PANE, x = 8, y = y + 2, text = text .. ":"}
      id = id + 1
      pda.popup{id = id, pane = ID_PANE, x = 100, y = y, w = 110, items = extra, sel = 1}
      choices[id] = extra
    elseif kind == "slider" then
      pda.label{id = id, pane = ID_PANE, x = 8, y = y + 2, text = text .. ":"}
      id = id + 1
      pda.slider{id = id, pane = ID_PANE, x = 100, y = y + 3, w = 120, value = 50}
    elseif kind == "field" then
      pda.label{id = id, pane = ID_PANE, x = 8, y = y + 2, text = text .. ":"}
      id = id + 1
      pda.field{id = id, pane = ID_PANE, x = 100, y = y + 2, w = 120, h = 16, max = 24,
                text = extra, style = "boxed"}
    end
    names[id] = text
    id, y = id + 1, y + ROW
  end
  -- ANCHOR_END: pane
  pda.button{id = ID_TOP, x = 4, y = H - 42, w = 50, text = "Top"}
  pda.button{id = ID_DONE, x = W - 54, y = H - 42, w = 50, text = "Done", style = "default"}
  pda.label{id = ID_SAID, x = 4, y = H - 18, w = W - 8, h = 16,
            text = "Scroll down for more.", style = "reversed"}
end

function app.control(id, value)
  if id == ID_DONE then said("Saved.")
  -- ANCHOR: top
  elseif id == ID_TOP then pda.set(ID_PANE, 0)   -- a pane's value: how far it is scrolled
  -- ANCHOR_END: top
  elseif names[id] then
    if choices[id] then
      said(names[id] .. ": " .. choices[id][value] .. ".")
    elseif type(value) == "boolean" then
      said(names[id] .. (value and ": on." or ": off."))
    else
      said(names[id] .. ": " .. tostring(value) .. ".")
    end
  end
end

return app
