-- Browse: the controls of pda.h revision 25 on three tabs. A table sorted by tapping its
-- column titles, a tree view under a path bar, and a list where several rows are chosen
-- at once for a batch action, with a field hint. An SDK example.

local app = {}

local ID_TABS, ID_SAID = 1, 2
local ID_TABLE = 10
local ID_PATH, ID_TREE = 20, 21
local ID_FILTER, ID_PICK, ID_ALL, ID_NONE, ID_DELETE, ID_COUNT = 30, 31, 32, 33, 34, 35

-- Table: name, size in KB, date.
local FILES = {
  {"budget.csv", 12, "2026-11-30"}, {"hedgerow.md", 4, "2026-12-02"},
  {"lane.png", 182, "2026-10-14"},  {"letters.txt", 38, "2026-12-08"},
  {"moths.csv", 9, "2026-09-21"},   {"orchard.jpg", 640, "2026-08-05"},
  {"recipes.md", 21, "2026-12-01"}, {"walks.gpx", 77, "2026-11-11"},
}

-- Tree: two spaces a level; "icon\tName".
local TREE = {
  "folder\tPDA", "  folder\tbooks", "    note\tmoths.md", "    note\tlanes.md",
  "  folder\tphotos", "    folder\tDecember 2026", "      folder\tWinter walk",
  "        star\tlane.jpg", "  folder\tsketches",
  "    note\tbarn.png", "folder\tMusic", "  heart\tbirdsong.wav",
}

local NAMES = {
  "Alder", "Ash", "Beech", "Birch", "Blackthorn", "Elder", "Hawthorn", "Hazel", "Holly",
  "Oak", "Rowan", "Willow",
}

local st = {path = {"Card", "PDA", "photos"}, shown = {}}

local function said(text)
  pda.set(ID_SAID, text)
end

local function on(tab, spec)
  spec.tabs, spec.tab = ID_TABS, tab
  return spec
end

-- ANCHOR: cell
local function cell(row, col, x, y, w, h, selected)
  local f = FILES[row]
  local fg = selected and pda.SELECT_TEXT or pda.TEXT
  if col == 2 then -- sizes on the right
    local s = f[2] .. " KB"
    pda.text(x + w - pda.text_width(s) - 4, y + 1, s, "std", fg)
  else
    pda.text(x + 2, y + 1, f[col], "std", fg)
  end
end

-- The app sorts its own rows when a title is tapped.
function app.sort(id, col, desc)
  table.sort(FILES, function(a, b)
    if a[col] == b[col] then return a[1] < b[1] end
    if desc then return a[col] > b[col] end
    return a[col] < b[col]
  end)
  pda.draw_controls()
  said("By " .. ({"name", "size", "date"})[col] .. (desc and ", from the end." or "."))
end
-- ANCHOR_END: cell

-- The names the filter lets through.
local function filter()
  local want = pda.get(ID_FILTER):lower()
  st.shown = {}
  for _, n in ipairs(NAMES) do
    if want == "" or n:lower():find(want, 1, true) then
      st.shown[#st.shown + 1] = n
    end
  end
  pda.items(ID_PICK, st.shown)
end

local function count()
  local n = #pda.checked(ID_PICK)
  pda.set(ID_COUNT, n == 0 and "None chosen" or n .. " chosen")
end

-- The path to tree row i: its parents' names, then its own.
local function path_to(i)
  local p, depth = {}, #TREE[i]:match("^ *") // 2
  for j = i, 1, -1 do
    local d = #TREE[j]:match("^ *") // 2
    if d == depth then
      table.insert(p, 1, TREE[j]:match("\t(.*)"))
      depth = depth - 1
    end
    if depth < 0 then break end
  end
  table.insert(p, 1, "Card")
  return p
end

function app.start()
  pda.title("Browse")
  pda.tabs{id = ID_TABS, x = 4, y = 19, w = 232, h = 17, items = {"Table", "Tree", "Pick"},
           style = "segment"}

  -- ANCHOR: table
  pda.table(on(1, {id = ID_TABLE, x = 4, y = 42, w = 232, h = 170, rows = #FILES, cols = 3,
                   widths = {0, 56, 76}, cell = cell, heads = {"Name", "Size", "Date"},
                   sort = 1}))
  -- ANCHOR_END: table

  -- ANCHOR: tree
  pda.tabs(on(2, {id = ID_PATH, x = 4, y = 40, w = 232, h = 16, items = st.path,
                  style = "path"}))
  pda.list(on(2, {id = ID_TREE, x = 4, y = 60, w = 232, h = 152, items = TREE,
                  style = "tree"}))
  -- ANCHOR_END: tree

  -- ANCHOR: pick
  pda.field(on(3, {id = ID_FILTER, x = 4, y = 40, w = 232, h = 16, max = 20,
                   style = "search", hint = "Filter trees"}))
  pda.list(on(3, {id = ID_PICK, x = 4, y = 60, w = 232, h = 124, items = NAMES,
                  style = "multi"}))
  pda.button(on(3, {id = ID_ALL, x = 4, y = 192, text = "All"}))
  pda.button(on(3, {id = ID_NONE, x = 38, y = 192, text = "None"}))
  pda.button(on(3, {id = ID_DELETE, x = 82, y = 192, text = "Delete"}))
  pda.label(on(3, {id = ID_COUNT, x = 136, y = 194, w = 100, text = "None chosen",
                   align = "right"}))
  -- ANCHOR_END: pick

  pda.label{id = ID_SAID, x = 4, y = 222, w = 232, text = "", font = "small"}
  st.shown = NAMES
  pda.draw_controls()
end

function app.control(id, value)
  if id == ID_TABLE then
    said("Open " .. FILES[value][1] .. ".")
  elseif id == ID_PATH then -- a part of the path: go back up to it
    for i = #st.path, value + 1, -1 do st.path[i] = nil end
    pda.items(ID_PATH, st.path)
    pda.draw_controls()
    said("Up to " .. st.path[value] .. ".")
  elseif id == ID_TREE then
    st.path = path_to(value)
    pda.items(ID_PATH, st.path)
    pda.draw_controls()
    said(TREE[value]:match("\t(.*)"))
  elseif id == ID_FILTER then
    filter()
    pda.draw_controls()
    count()
  elseif id == ID_PICK then
    count()
  elseif id == ID_ALL or id == ID_NONE then
    pda.checked(ID_PICK, id == ID_ALL)
    count()
  elseif id == ID_DELETE then
    -- ANCHOR: batch
    local gone = pda.checked(ID_PICK)
    for k = #gone, 1, -1 do
      local name = table.remove(st.shown, gone[k])
      for i, n in ipairs(NAMES) do
        if n == name then table.remove(NAMES, i) break end
      end
    end
    pda.items(ID_PICK, st.shown)
    pda.draw_controls()
    count()
    said("Deleted " .. #gone .. ".")
    -- ANCHOR_END: batch
  end
end

return app
