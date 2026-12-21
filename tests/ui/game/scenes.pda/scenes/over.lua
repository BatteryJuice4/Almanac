-- ANCHOR: all
local scene = require("scene")
local over = {}
local got, visits = 0, 0 -- kept between visits: a scene is loaded once

function over.enter(n)
  got = n
  visits = visits + 1
  scene.data.best = math.max(scene.data.best, n)
  pda.button{id = 1, x = 40, y = 150, w = 70, h = 20, text = "Title"}
  pda.button{id = 2, x = 130, y = 150, w = 70, h = 20, text = "Back"}
end

function over.leave(to)
  scene.data.went = to
end

function over.draw()
  pda.fill_rect(0, 0, 240, 140, pda.WHITE) -- above the buttons: draw runs after the controls
  pda.text(60, 60, "All " .. got .. " caught!", "large", pda.BLACK)
  pda.text(60, 100, "Visits: " .. visits, "std", pda.BLACK)
end

function over.control(id)
  if id == 1 then
    scene.forget()
    scene.go("title")
  elseif id == 2 then
    scene.back() -- play again with the same number
  end
end

return over
-- ANCHOR_END: all
