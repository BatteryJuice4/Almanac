-- Fruit Stand: an app in five languages (pda.h revision 33). The manifest lists them
-- ("languages", English first as the default) and the app's name in each ("names"); the
-- text is in lang/<tag>.txt and comes through pda.tr(), which also picks the right plural
-- for a count. The system chooses the language from the user's list in Settings >
-- Language when the app starts.

local app = {}

local ID_HELLO, ID_COUNT, ID_MINUS, ID_PLUS, ID_YOURS, ID_SHOWN = 1, 2, 3, 4, 5, 6
local apples = 1

-- ANCHOR: count
local function count_text()
  return pda.tr("apples", apples)   -- "apples.one", "apples.few"... as the language says
end
-- ANCHOR_END: count

function app.start()
  pda.title(pda.tr("title"))
  pda.label{id = ID_HELLO, x = 8, y = 24, w = 224, h = 40, text = pda.tr("hello"),
            style = "wrap"}
  pda.label{id = ID_COUNT, x = 8, y = 76, w = 224, text = count_text(), font = "bold"}
  pda.button{id = ID_MINUS, x = 20, y = 100, w = 90, h = 30, text = "-", font = "large"}
  pda.button{id = ID_PLUS, x = 130, y = 100, w = 90, h = 30, text = "+", font = "large"}
  pda.label{id = ID_YOURS, x = 8, y = 150, w = 224, h = 30, font = "small", style = "wrap",
            text = pda.tr("yours", table.concat(pda.language(), ", "))}
  pda.label{id = ID_SHOWN, x = 8, y = 182, w = 224, font = "small",
            text = pda.tr("shown", pda.app_language())}
end

function app.control(id)
  if id == ID_MINUS and apples > 0 then
    apples = apples - 1
  elseif id == ID_PLUS then
    apples = apples + 1
  end
  pda.set(ID_COUNT, count_text())
end

return app
