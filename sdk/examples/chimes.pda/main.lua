-- Chimes: playing sounds (pda.h revision 49): pda.play with WAV files in the package, the
-- played callback when one ends, pda.play_stop and pda.play_position.
local app = {}

local BELL, HUM, STOP, STATUS, SOFT = 1, 2, 3, 4, 5
local playing -- the name of what plays

local function say(text) pda.set(STATUS, text) end

-- ANCHOR: play
local function play(name, file)
  local volume = pda.get(SOFT) and 30 or nil -- nil: the user's speaker volume
  local ok, why = pda.play("pkg:sounds/" .. file, volume)
  if ok then
    playing = name
    say("Playing the " .. name .. ".")
  elseif why == "no speaker" then
    say("No speaker: plug in the audio module.")
  else
    say("Could not play the " .. name .. ": " .. why .. ".")
  end
end

function app.played(why) -- the sound ended, or why it stopped
  if why then
    say("The " .. playing .. " stopped: " .. why .. ".")
  else
    say("The " .. playing .. " played to the end.")
  end
  playing = nil
end
-- ANCHOR_END: play

function app.start()
  pda.title("Chimes")
  pda.button {id = BELL, x = 8, y = 28, text = "Bell"}
  pda.button {id = HUM, x = 60, y = 28, text = "Hum"}
  pda.button {id = STOP, x = 112, y = 28, text = "Stop"}
  pda.checkbox {id = SOFT, x = 8, y = 54, text = "Softly"}
  pda.label {id = STATUS, x = 8, y = 80, w = 224, text = "Tap a sound."}
end

function app.control(id)
  if id == BELL then
    play("bell", "bell.wav")
  elseif id == HUM then
    play("hum", "hum.wav")
  elseif id == STOP and playing then
    local ms = pda.play_position() or 0
    pda.play_stop() -- no played() for this
    say(string.format("The %s stopped after %.1f s.", playing, ms / 1000))
    playing = nil
  end
end

return app
