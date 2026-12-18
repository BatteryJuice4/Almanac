-- Notebook: a rich-text field (pda.h revision 61). The text stays Markdown, exactly as typed, and
-- reads as it will look; the buttons and the OS's Format menu put marks around the selection, and
-- the line at the bottom says what is at the cursor.
local app = {}

local NOTE, SAID = 1, 2
local BUTTONS = { -- id, label, format
  {10, "B", "bold"}, {11, "I", "italic"}, {12, "S", "strike"}, {13, "<>", "code"},
  {14, "H", "heading"}, {15, "List", "list"}, {16, "Quote", "quote"},
}
local START = "# Garden plan\nSow **peas** early, and *never* in frost.\n- Beans\n" ..
              "- ~~Leeks~~ Kale\n> Water at dusk.\nKeep the soil near `pH 6.5`."

local function say()
  local names = {}
  for _, b in ipairs(BUTTONS) do
    if pda.text_formats(NOTE)[b[3]] then
      names[#names + 1] = b[3]
    end
  end
  pda.set(SAID, #names > 0 and "Here: " .. table.concat(names, ", ") or "Here: plain")
end

function app.start()
  pda.title("Notebook")
  local x = 4
  for _, b in ipairs(BUTTONS) do
    local w = pda.text_width(b[2]) + 12
    pda.button{id = b[1], x = x, y = 20, w = w, text = b[2], style = "small"}
    x = x + w + 3
  end
  -- ANCHOR: rich
  pda.field{id = NOTE, x = 4, y = 42, w = 232, h = 150, multiline = true, rich = true,
            max = 2000, text = START}
  -- ANCHOR_END: rich
  pda.label{id = SAID, x = 4, y = 200, w = 232, text = ""}
  pda.focus(NOTE)
  say()
end

-- ANCHOR: buttons
function app.control(id)
  for _, b in ipairs(BUTTONS) do
    if id == b[1] then
      pda.format_text(NOTE, b[3]) -- around the selection, or taken away
    end
  end
  say()
end
-- ANCHOR_END: buttons

return app
