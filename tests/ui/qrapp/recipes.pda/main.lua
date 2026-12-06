-- Recipes: a test app for scanned codes (tests/ui/camera.txt, docs/qr.md): its manifest
-- takes ALMANAC: codes of KIND recipe; it shows the code it was opened with.
local app = {}

function app.start()
  pda.title("Recipes")
end

function app.draw()
  local title = pda.qr_field("TITLE")
  local body = pda.qr_body()
  if not body then
    pda.text(8, 40, "Opened without a code.")
    return
  end
  pda.text(8, 24, title or "(no title)", "bold")
  pda.text(8, 44, "Serves: " .. (pda.qr_field("X-SERVES") or "?"))
  local y = 64
  for line in body:gmatch("[^\n]+") do
    pda.text(8, y, "- " .. line)
    y = y + 16
  end
  pda.text(8, 200, "Kind: " .. (pda.qr_field("KIND") or "?") .. ", " .. #body .. " bytes")
end

return app
