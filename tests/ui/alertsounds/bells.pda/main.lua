-- Bells: an app with its own notification sounds (pda.h revision 71): "sounds" and
-- "notify_sound" in manifest.json, pda.notify's sound. tests/ui/alertsounds.txt taps it.
local app = {}
local OWN, DING, QUIET, OLD = 1, 2, 3, 4

function app.start()
  pda.title("Bells")
  pda.button{id = OWN, x = 8, y = 30, w = 224, text = "Notify (the app's own sound)"}
  pda.button{id = DING, x = 8, y = 56, w = 224, text = "Notify with Ding"}
  pda.button{id = QUIET, x = 8, y = 82, w = 224, text = "Notify quietly"}
  pda.button{id = OLD, x = 8, y = 108, w = 224, text = "pda.sound(\"message\")"}
end

function app.control(id)
  if id == OWN then
    pda.notify("Bells", "its own sound", "")
  elseif id == DING then
    pda.notify("Bells", "Ding", "ding")
  elseif id == QUIET then
    pda.notify("Bells", "no sound", "none")
  elseif id == OLD then
    pda.sound("message")
  end
end

return app
