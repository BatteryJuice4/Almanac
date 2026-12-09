-- Rows: menus on list and table rows (pda.h revision 15) and rows dragged to a new place
-- (revision 16). An SDK example: hold the pen still on a row for half a second and its
-- menu opens; a quick tap still selects; drag a shopping row by its grip to move it.

local app = {}

local ID_LIST, ID_TABLE, ID_SAID = 1, 2, 3

local items = {"Bread", "Milk", "Apples", "Cheese", "Tea", "Eggs", "Rice"}
local chores = {{"Bins", "Mon"}, {"Hoover", "Wed"}, {"Windows", "Sat"}}

local function said(text)
  pda.set(ID_SAID, text)
end

local function cell(row, col, x, y, w, h, selected)
  local c = chores[row]
  local fg = selected and pda.SELECT_TEXT or pda.TEXT
  local s = col == 1 and c[1] or c[2]
  if c.done and col == 1 then
    s = s .. " (done)"
  end
  pda.text(x + 2, y + 1, s, "std", fg)
end

function app.start()
  pda.title("Rows")
  pda.label{id = 4, x = 4, y = 20, text = "Shopping", font = "bold"}
  -- ANCHOR: list
  pda.list{id = ID_LIST, x = 4, y = 36, w = 232, h = 82, items = items,
           row_menu = {"Move to Top", "Duplicate", "Delete"}, style = "reorder"}
  -- ANCHOR_END: list
  pda.label{id = 5, x = 4, y = 124, text = "Chores", font = "bold"}
  pda.table{id = ID_TABLE, x = 4, y = 140, w = 232, h = 54, rows = #chores, cols = 2,
            widths = {150, 0}, cell = cell, row_menu = {"Done", "Delete"}}
  pda.label{id = ID_SAID, x = 4, y = 200, w = 232, text = "Hold a row for its menu."}
end

-- ANCHOR: row_menu
function app.row_menu(id, row, item)
  if id == ID_LIST then
    local name = items[row]
    local chosen = row
    if item == 1 then
      table.remove(items, row)
      table.insert(items, 1, name)
      chosen = 1
    elseif item == 2 then
      table.insert(items, row + 1, name)
      chosen = row + 1
    else
      table.remove(items, row)
      chosen = math.min(row, #items)
    end
    pda.items(ID_LIST, items)
    pda.set(ID_LIST, chosen)
    said(({"Moved ", "Copied ", "Deleted "})[item] .. name .. ".")
  else
    local c = chores[row]
    if item == 1 then
      c.done = true
    else
      table.remove(chores, row)
    end
    pda.rows(ID_TABLE, #chores) -- also draws it again
    said((item == 1 and "Done: " or "Deleted ") .. c[1] .. ".")
  end
end
-- ANCHOR_END: row_menu

-- ANCHOR: row_moved
function app.row_moved(id, from, to)
  local name = table.remove(items, from)
  table.insert(items, to, name)
  pda.items(ID_LIST, items)
  pda.set(ID_LIST, to)
  said("Moved " .. name .. " to " .. to .. ".")
end
-- ANCHOR_END: row_moved

function app.control(id, value)
  if id == ID_LIST then
    said("Chose " .. items[value] .. ".")
  end
end

return app
