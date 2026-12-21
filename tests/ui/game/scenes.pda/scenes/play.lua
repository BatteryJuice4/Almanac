local scene = require("scene")
local play = {}
local x, caught, goal, clock

function play.enter(n)
  x, caught, goal, clock = 0, 0, n or 3, 0 -- 3 when started here (scenestart.txt)
  pda.frames(20)
end

function play.draw()
  pda.clear(pda.WHITE)
  pda.text(4, 4, "Caught " .. caught .. " of " .. goal, "std", pda.BLACK)
  pda.fill_rect(x, 120, 10, 10, pda.BLACK)
end

function play.frame(dt)
  clock = clock + dt
  x = (x + 4) % 230
  if clock >= 500 then -- a dot caught every half second
    clock = clock - 500
    caught = caught + 1
    if caught == goal then
      scene.go("over", caught)
      return
    end
  end
  play.draw()
end

return play
