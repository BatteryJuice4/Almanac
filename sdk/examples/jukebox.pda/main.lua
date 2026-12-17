-- Jukebox: the music player (pda.h revision 53). The card's music folder listed with
-- pda.documents("music"), its tags read with pda.media_tags, a queue played with
-- pda.media_play; the media callback says what the player does. The music goes on when the
-- app closes: the note in the launcher's title row opens Now Playing.
local app = {}

local LIST, PLAY, NEXT, STOP, STATUS = 1, 2, 3, 4, 5
local names = {}

local function say(text) pda.set(STATUS, text) end

-- ANCHOR: list
local function load()
  names = pda.documents("music") or {}
  local rows = {}
  for i, name in ipairs(names) do
    local tags = pda.media_tags("music", name)
    rows[i] = (tags and tags.title ~= "") and tags.title or name
  end
  pda.items(LIST, rows)
  if #names == 0 then say("No music in PDA/music on the card.") end
end
-- ANCHOR_END: list

local function show_now()
  local st = pda.media_status()
  if st.state == "stopped" then
    say("Tap a song, then Play.")
  else
    say(string.format("%s: %s (%d of %d)", st.state == "playing" and "Playing" or "Paused",
                      st.title ~= "" and st.title or st.name, st.index, st.count))
  end
end

-- ANCHOR: play
function app.control(id)
  if id == PLAY then
    local row = pda.get(LIST)
    if not row or row < 1 then return say("Tap a song first.") end
    local ok, why = pda.media_play("music", names, row)
    if not ok then say("Can't play it: " .. why .. ".") end
  elseif id == NEXT then
    pda.media_skip(1)
  elseif id == STOP then
    pda.media_stop()
  end
end

function app.media(what, value)
  if what == "ended" then
    say("The list played to the end.")
  elseif what == "error" then
    say("Song " .. value .. " can't be played.")
  else
    show_now()
  end
end
-- ANCHOR_END: play

function app.start()
  pda.title("Jukebox")
  pda.list {id = LIST, x = 4, y = 20, w = 232, h = 150}
  pda.button {id = PLAY, x = 4, y = 176, text = "Play"}
  pda.button {id = NEXT, x = 50, y = 176, text = "Next"}
  pda.button {id = STOP, x = 96, y = 176, text = "Stop"}
  pda.label {id = STATUS, x = 4, y = 200, w = 232, text = ""}
  load()
  show_now()
end

return app
