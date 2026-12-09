-- QR Code: whatever is typed becomes a QR code (pda.h revision 23), with a choice of
-- error correction and the symbol picker for characters that are hard to write.
local app = {}

local TEXT, CODE, LEVEL, SYMBOL, INFO = 1, 2, 3, 4, 5
local STYLES = {"medium", "low", "quartile", "high"} -- "medium" is the default (0)

local function info()
  local size = pda.get(CODE)
  pda.set(INFO, size > 0 and string.format("Version %d, %d x %d", (size - 17) // 4, size, size)
                or "")
end

function app.start()
  pda.title("QR Code")
  pda.field{id = TEXT, x = 4, y = 20, w = 232, h = 18, text = "https://example.org",
            max = 300, style = "boxed"}
  -- ANCHOR: qr
  pda.qr{id = CODE, x = 30, y = 42, w = 180, h = 160, text = "https://example.org"}
  -- ANCHOR_END: qr
  pda.label{id = INFO, x = 4, y = 205, w = 232, text = "", font = "small", align = "center"}
  pda.popup{id = LEVEL, x = 4, y = 222, w = 110, items = {"Medium", "Low", "Quartile", "High"},
            value = 1}
  pda.button{id = SYMBOL, x = 160, y = 222, text = "Symbol..."}
  pda.focus(TEXT)
  pda.draw_controls()
  info()
end

function app.control(id, value)
  if id == TEXT then
    pda.set(CODE, value) -- a new code at once
    info()
  elseif id == LEVEL then
    pda.style(CODE, value == 1 and 0 or STYLES[value])
    pda.draw_controls()
    info()
  elseif id == SYMBOL then
    -- ANCHOR: symbol
    local c = pda.pick_symbol()
    if c then
      local t = pda.get(TEXT) .. c
      pda.set(TEXT, t)
      pda.set(CODE, t)
      info()
    end
    -- ANCHOR_END: symbol
  end
end

return app
