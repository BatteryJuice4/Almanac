-- Crumbs: deleting at once and offering Undo with a short message (pda.h revision 54):
-- pda.toast shows "... deleted" with an action; app.toast(id, used) says whether it was used.
local app = {}

local ID_LIST, ID_SAID = 1, 2

local items = {"Bread", "Milk", "Apples", "Cheese", "Tea", "Eggs"}
local undo -- {id =, name =, row =}: what the message showing can put back

local function said(text)
  pda.set(ID_SAID, text)
end

function app.start()
  pda.title("Crumbs")
  pda.list{id = ID_LIST, x = 4, y = 20, w = 232, h = 120, items = items,
           row_menu = {"Delete"}}
  pda.label{id = ID_SAID, x = 4, y = 148, w = 232, text = "Hold a row to delete it."}
end

-- ANCHOR: toast
function app.row_menu(id, row, item)
  local name = table.remove(items, row) -- deleted at once, no question asked
  pda.items(ID_LIST, items)
  undo = {name = name, row = row}
  undo.id = pda.toast(name .. " deleted", "Undo")
end

function app.toast(id, used)
  if not undo or id ~= undo.id then
    return -- an older message
  end
  if used then
    table.insert(items, undo.row, undo.name)
    pda.items(ID_LIST, items)
    pda.set(ID_LIST, undo.row)
    said(undo.name .. " is back.")
  else
    said(undo.name .. " is gone for good.")
  end
  undo = nil
end
-- ANCHOR_END: toast

return app
