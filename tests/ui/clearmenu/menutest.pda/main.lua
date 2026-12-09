-- Menu Test (tests/ui/clearmenu.txt): menus set once stay after pda.clear_controls().
local app = {}
function app.start()
  pda.menu{{"Things", {1, "First", "F"}, {2, "Second"}}}
  pda.label{id = 1, x = 8, y = 30, text = "Before"}
  pda.clear_controls()
  pda.title("Menu Test")
  pda.label{id = 2, x = 8, y = 30, text = "After clear_controls"}
end
function app.menu(id)
  pda.clear_controls()
  pda.title("Menu Test")
  pda.label{id = 3, x = 8, y = 30, text = "Chose " .. id}
  pda.draw_controls()
end
return app
