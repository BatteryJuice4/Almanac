-- Greeter: an app with a settings page (pda.h revision 19). The page is described in
-- manifest.json ("settings"), so Settings > App Settings > Greeter shows it without starting the
-- app; Options > Settings... opens the same page from here.

local app = {}

local ID_SAID = 1
local MENU_SETTINGS = 1

-- ANCHOR: greet
local function greeting()
  local _, style = pda.setting("style")   -- a choice: its number and its name
  local line = style .. ", " .. pda.setting("name") .. "!"
  if pda.setting("shout") then
    line = string.upper(line)
  end
  local lines = {}
  for i = 1, pda.setting("times") do
    lines[i] = line
  end
  return table.concat(lines, "\n")
end
-- ANCHOR_END: greet

function app.start()
  pda.title("Greeter")
  pda.label{id = ID_SAID, x = 8, y = 30, w = 224, h = 120, text = greeting(),
            style = "wrap"}
  pda.label{id = 2, x = 8, y = 200, w = 224, text = "Change me in Settings > App Settings.",
            font = "small"}
  pda.menu{{"Options", {MENU_SETTINGS, "Settings...", "S"}}}
end

-- ANCHOR: menu
function app.menu(id)
  if id == MENU_SETTINGS and pda.settings_page() then
    pda.set(ID_SAID, greeting())
  end
end
-- ANCHOR_END: menu

return app
