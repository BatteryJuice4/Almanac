-- For tests/ui/sounds.txt: pda.sound() and pda.beep(), a button for each.
local app = {}
local names = {"key", "message", "alarm", "none"}

function app.start()
  pda.title("Sound Test")
  for i, name in ipairs(names) do
    pda.button {id = i, x = 10, y = 10 + i * 24, w = 90, text = name}
  end
  pda.button {id = 5, x = 10, y = 130, w = 90, text = "beep"}
end
function app.draw()
  pda.text(120, 36, "sound: " .. tostring(pda.feature("sound")))
  pda.text(120, 56, "vibrate: " .. tostring(pda.feature("vibrate")))
end
function app.control(id)
  if id == 5 then pda.beep(1000, 50) else pda.sound(names[id]) end
end

return app
