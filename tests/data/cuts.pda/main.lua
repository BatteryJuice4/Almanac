-- The language check's test app (tests/ui/cuts.txt): English fits, its German does not.
local app = {}

function app.start()
  pda.title(pda.tr("title"))
  pda.label{id = 1, x = 8, y = 30, w = 100, text = pda.tr("save")}
  pda.button{id = 2, x = 8, y = 60, w = 60, text = pda.tr("ok")}
  pda.label{id = 3, x = 8, y = 100, w = 110, h = 24, style = "wrap", font = "small",
            text = pda.tr("note")}
  pda.label{id = 4, x = 8, y = 140, w = 224, text = pda.tr("long")}
end

return app
