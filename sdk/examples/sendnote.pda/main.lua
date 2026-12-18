-- Send Note: token fields (pda.h revision 57). Tap after the names to write another: Return,
-- Tab or a comma makes it a token, and names from the address list are suggested as you
-- write. Tap a token to choose it, then its x (or Backspace) takes it out.
local app = {}

local TO, TAGS, NOTE, SEND, SAID = 1, 2, 3, 4, 5
local people = {"Ada Lovelace", "Ben Okafor", "Bea Martin", "Cy Young", "Dee Novak"}

function app.start()
  pda.title("Send Note")
  pda.label{id = 10, x = 4, y = 22, text = "To:"}
  -- ANCHOR: tokens
  pda.tokens{id = TO, x = 40, y = 18, w = 196, h = 46, tokens = {"Ada Lovelace"},
             suggest = people, hint = "Names, then Return"}
  -- ANCHOR_END: tokens
  pda.label{id = 11, x = 4, y = 74, text = "Tags:"}
  pda.tokens{id = TAGS, x = 40, y = 70, w = 196, h = 24, tokens = {"work", "soon"}}
  pda.field{id = NOTE, x = 4, y = 102, w = 232, h = 64, multiline = true}
  pda.button{id = SEND, x = 4, y = 176, text = "Send"}
  pda.label{id = SAID, x = 4, y = 202, w = 232, text = ""}
end

-- ANCHOR: control
function app.control(id, index, what, text)
  if (id == TO or id == TAGS) and (text or what == "remove") then -- text: nil if gone since
    local where = id == TO and "To" or "Tags"
    if what == "add" then
      pda.set(SAID, where .. ": added " .. text .. ".")
    elseif what == "remove" then
      pda.set(SAID, where .. ": took out number " .. index .. ".")
    else -- "choose"
      pda.set(SAID, where .. ": " .. text .. " chosen.")
    end
  elseif id == SEND then
    local to = pda.tokens_get(TO)
    if #to == 0 then
      pda.set(SAID, "Who is it for?")
    else
      pda.set(SAID, "Sent to " .. table.concat(to, ", ") .. ".")
    end
  end
end
-- ANCHOR_END: control

return app
