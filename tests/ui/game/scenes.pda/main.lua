-- Scenes: the test app for sdk/lua/scene.lua (tests/ui/scenes.txt). A title with a button, a scene
-- that runs frames, and an end that reads what the scenes share; Back goes to the scene before.
-- scene.lua itself is copied in by the test from sdk/lua/.
local scene = require("scene")
return scene.app{
  first = "title",
  start = function()
    scene.data.best = 0
  end,
}
