-- Scores: a score sheet in an editable grid (pda.h revision 55). Tap a cell, tap it again or
-- just write to fill it in; Return goes down, Tab across. Total is worked out by the app in a
-- locked column; a tap on a column's title sorts the players by it.
local app = {}

local GRID, ADD, CLEAR, SAID = 1, 2, 3, 4
local ROUNDS = 3
local TOTAL = ROUNDS + 2 -- the column after the name and the rounds

local function total(row)
  local sum = 0
  for c = 2, ROUNDS + 1 do
    sum = sum + (tonumber(pda.cell(GRID, row, c)) or 0)
  end
  pda.cell(GRID, row, TOTAL, sum ~= 0 and tostring(sum) or "")
end

function app.start()
  pda.title("Scores")
  -- ANCHOR: grid
  pda.grid{id = GRID, x = 4, y = 20, w = 232, h = 150, cols = TOTAL, max_rows = 12,
           widths = {0, 32, 32, 32, 52}, heads = {"Player", "1", "2", "3", "Total"},
           cells = {{"Ada", "12", "7"}, {"Ben", "9", "15"}, {"Cy", "", "11"}},
           locked = {TOTAL}}
  -- ANCHOR_END: grid
  for row = 1, pda.grid_rows(GRID) do
    total(row)
  end
  pda.button{id = ADD, x = 4, y = 176, text = "Add Player"}
  pda.button{id = CLEAR, x = 90, y = 176, text = "Clear Round"}
  pda.label{id = SAID, x = 4, y = 200, w = 232, text = "Tap a cell to fill it in."}
end

-- ANCHOR: control
function app.control(id, row, col, changed)
  if id == GRID and changed then
    if col > 1 and col <= ROUNDS + 1 then
      total(row)
    end
    pda.set(SAID, "Changed " .. (pda.cell(GRID, row, 1) ~= "" and pda.cell(GRID, row, 1)
                                 or "row " .. row) .. ".")
  elseif id == ADD then
    local rows = pda.grid_rows(GRID)
    if rows < 12 then
      pda.grid_rows(GRID, rows + 1)
      pda.grid_cursor(GRID, rows + 1, 1) -- write the name now
      pda.set(SAID, "Write the new player's name.")
    end
  elseif id == CLEAR then
    local _, c = pda.grid_cursor(GRID)
    if c and c > 1 and c <= ROUNDS + 1 then
      for r = 1, pda.grid_rows(GRID) do
        pda.cell(GRID, r, c, "")
        total(r)
      end
      pda.set(SAID, "Round " .. (c - 1) .. " cleared.")
    else
      pda.set(SAID, "Choose a cell in a round first.")
    end
  end
end
-- ANCHOR_END: control

function app.sort(id, col, desc)
  pda.set(SAID, "Sorted by " .. (col == 1 and "name" or col == TOTAL and "total"
                                  or "round " .. (col - 1)) .. ".")
end

return app
