-- Postcard: handing things to other apps and being handed them (pda.h revision 45):
-- pda.open, pda.share, pda.launch_reason and pda.launch_text. Its manifest says it opens
-- postcard: links and .card files ("opens") and takes text sent to it ("receives").
local app = {}

local TEXT, MAIL, SHARE, FROM = 1, 2, 3, 4

-- %XX for everything but letters, digits and a few marks, as a link's query wants.
local function encode(s)
  return (s:gsub("[^%w%-%._~]", function(c) return string.format("%%%02X", c:byte()) end))
end

-- ANCHOR: launched
function app.start()
  pda.title("Postcard")
  local why = pda.launch_reason()
  local text = "Wish you were here!"
  local from = "Started from the launcher."
  if why == "share" then -- text sent here with Send To
    text = pda.launch_text()
    from = "Sent here from another app."
  elseif why == "open" then -- a postcard: link or a .card file
    local what = pda.launch_text()
    from = "Opened " .. what
    text = what:match("^postcard:(.*)") or pda.read(what) or ""
  end
  -- ANCHOR_END: launched
  pda.field {id = TEXT, x = 8, y = 28, w = 224, h = 80, text = text, max = 300, multiline = true}
  pda.button {id = MAIL, x = 8, y = 116, text = "Mail It"}
  pda.button {id = SHARE, x = 80, y = 116, text = "Send To..."}
  pda.label {id = FROM, x = 8, y = 144, w = 224, h = 40, text = from, style = "wrap"}
end

-- ANCHOR: handing
function app.control(id)
  local text = pda.get(TEXT)
  local ok, why
  if id == MAIL then
    ok, why = pda.open("mailto:sam@example.org?subject=Postcard&body=" .. encode(text))
  elseif id == SHARE then
    ok, why = pda.share(text)
  end
  if ok == nil then
    pda.alert("Postcard", "Can't: " .. why .. ".")
  end
end
-- ANCHOR_END: handing

return app
