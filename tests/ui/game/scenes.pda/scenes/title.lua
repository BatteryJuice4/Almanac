local scene = require("scene")
local title = {}

function title.enter()
  pda.button{id = 1, x = 80, y = 150, w = 80, h = 20, text = "Play"}
end

function title.draw()
  pda.fill_rect(0, 0, 240, 140, pda.WHITE) -- above the buttons: draw runs after the controls
  pda.text(70, 60, "Dot Catcher", "large", pda.BLACK)
  pda.text(70, 100, "Best: " .. scene.data.best, "std", pda.BLACK)
end

function title.control(id)
  if id == 1 then
    scene.go("play", 3)
  end
end

return title
