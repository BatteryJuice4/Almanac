-- pda.find and pda.find_bar on a field (tests/ui/textview.txt).
local app = {}
local TEXT = "The cat sat on the mat. A dog came by; the cat ran.\nCats like sun. " ..
             "Dogs like walks. One more cat at the end of a long line of text, scrolled."
function app.start()
  pda.title("Find Test")
  pda.field{id = 1, x = 4, y = 20, w = 232, h = 80, text = TEXT, max = 400, style = "view"}
  pda.label{id = 2, x = 4, y = 110, w = 232, text = "-"}
  pda.button{id = 3, x = 4, y = 130, text = "Next"}
  pda.button{id = 4, x = 50, y = 130, text = "Prev"}
  pda.button{id = 5, x = 96, y = 130, text = "Bar"}
  pda.button{id = 6, x = 140, y = 130, text = "None"}
  pda.draw_controls()
end
local function show(n, count)
  pda.set(2, string.format("%s of %d", n and tostring(n) or "none", count))
end
function app.control(id)
  if id == 3 then show(pda.find(1, "CAT", 1))
  elseif id == 4 then show(pda.find(1, "cat", -1))
  elseif id == 6 then show(pda.find(1, "zebra"))
  elseif id == 5 then
    local n = pda.find_bar(1)
    pda.set(2, "bar: " .. tostring(n))
  end
end
return app
