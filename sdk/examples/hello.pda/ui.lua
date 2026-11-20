-- A module loaded with require("ui").
local M = {}

function M.footer(text)
  local y = pda.SCREEN_H - pda.font_height("small") - 2
  pda.line(0, y - 3, pda.SCREEN_W - 1, y - 3, pda.FRAME)
  pda.text(4, y, text, "small")
end

return M
